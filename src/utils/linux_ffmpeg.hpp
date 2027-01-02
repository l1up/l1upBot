#pragma once
#ifdef GEODE_IS_WINDOWS

#include <Windows.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

// Under Wine ffmpeg.exe doesn't get to the encoder of NVIDIA cards, an ffmpeg of the
// system itself does. Wine can start it, but can't tell when it ends: a small script
// writes that down.
class LinuxFfmpeg {
    std::filesystem::path m_script, m_done;

    static std::string quote(std::string const& text) {
        std::string quoted = "'";
        for (char c : text) c == '\'' ? quoted += "'\\''" : quoted += c;
        return quoted + "'";
    }

    // Each argument in quotes, so the shell takes nothing in them as its own.
    static std::string quoteAll(std::string const& args) {
        std::string all, word;
        bool inQuotes = false, any = false;
        for (char c : args + " ") {
            if (c == '"') {
                inQuotes = !inQuotes;
                any = true;
            }
            else if (c == ' ' && !inQuotes) {
                if (any) all += " " + quote(word);
                word.clear();
                any = false;
            }
            else {
                word += c;
                any = true;
            }
        }
        return all;
    }

public:
    explicit LinuxFfmpeg(std::filesystem::path const& folder)
        : m_script(folder / "linux_ffmpeg.sh"), m_done(folder / "linux_ffmpeg.done") {}

    // What Linux calls a path, in UTF-8.
    static std::string unixPath(std::filesystem::path const& path) {
        HMODULE module = GetModuleHandleW(L"kernel32.dll");
        auto find = module ? reinterpret_cast<char*(__cdecl*)(LPCWSTR)>(GetProcAddress(module, "wine_get_unix_file_name")) : nullptr;
        char* name = find ? find(path.wstring().c_str()) : nullptr;
        if (!name) return "";

        std::string result = name;
        HeapFree(GetProcessHeap(), 0, name);
        return result;
    }

    // Uses the first ffmpeg that can encode with `codec`.
    bool start(std::string const& codec, std::filesystem::path const& folder, std::string const& args, std::filesystem::path const& log) {
        std::error_code ec;
        std::filesystem::remove(m_done, ec);

        std::string script = unixPath(m_script), done = unixPath(m_done);
        if (script.empty() || done.empty()) return false;
        {
            std::string text = "#!/bin/sh\n"
                "log=" + quote(unixPath(log)) + "\n"
                "done=" + quote(done) + "\n"
                "codec=" + quote(codec) + "\n"
                "beside=" + quote(unixPath(folder / "ffmpeg")) + "\n"
                "encode() { \"$@\" -nostdin" + quoteAll(args) + "; }\n"
                + R"SCRIPT(
exec </dev/null >>"$log" 2>&1
unset LD_PRELOAD
PATH="$PATH:/usr/local/bin:/usr/bin:/bin"
finish() { echo "$1" > "$done.new"; mv "$done.new" "$done"; exit; }

limit=
command -v timeout >/dev/null && limit='timeout 15'

# A tiny video first, to see if this ffmpeg gets to the graphics card.
use() {
  name=$1
  shift
  if ! command -v "$1" >/dev/null; then echo "$name: not there"; return; fi
  echo "$name: trying $1"
  $limit "$@" -nostdin -v error -f lavfi -i color=size=640x360:rate=60:duration=0.1 -pix_fmt yuv420p -c:v "$codec" -f null - || return
  : > "$log"
  echo "Using $name"
  encode "$@"
  finish $?
}

use 'next to ffmpeg.exe' "$beside"
use 'in PATH' ffmpeg

# Steam runs games in a container without the system's programs, and has a tool to
# start one outside of it.
outside='unset LD_LIBRARY_PATH LD_PRELOAD
PATH="$PATH:/usr/local/bin:/usr/bin:/bin:$HOME/.local/bin:$HOME/bin:/run/current-system/sw/bin:/etc/profiles/per-user/$USER/bin:$HOME/.nix-profile/bin:/home/linuxbrew/.linuxbrew/bin:/var/lib/flatpak/exports/bin"
exec ffmpeg "$@"'

client=$(command -v steam-runtime-launch-client)
oldifs=$IFS
IFS=:
for dir in /usr/lib/pressure-vessel/from-host $STEAM_COMPAT_TOOL_PATHS "$STEAM_COMPAT_CLIENT_INSTALL_PATH" "$HOME/.steam/root"; do
  for sub in bin pressure-vessel/bin steamrt64/pv-runtime/steam-runtime-steamrt/bin steamrt64/pv-runtime/steam-runtime-steamrt/pressure-vessel/bin ubuntu12_64/steam-runtime-sniper/pressure-vessel/bin ubuntu12_32/steam-runtime/amd64/usr/bin; do
    [ -z "$client" ] && [ -x "$dir/$sub/steam-runtime-launch-client" ] && client=$dir/$sub/steam-runtime-launch-client
  done
done
IFS=$oldifs
use 'outside of the container' "${client:-steam-runtime-launch-client}" --alongside-steam -- /bin/sh -c "$outside" ffmpeg
command -v flatpak-spawn >/dev/null && use 'outside of the flatpak' flatpak-spawn --host /bin/sh -c "$outside" ffmpeg

# The system's files, as far as the container has them.
host=/run/host/usr
libs=
for dir in lib64 lib/x86_64-linux-gnu lib; do
  for sub in '' /nvidia /nvidia/current /pulseaudio /blas /lapack; do libs="$libs$host/$dir$sub:"; done
done
for program in $host/bin/ffmpeg $host/local/bin/ffmpeg; do
  use "$program" "$program"
  [ -e "$program" ] || continue
  for loader in $host/lib64 $host/lib/x86_64-linux-gnu $host/lib /run/host/lib64; do
    loader=$loader/ld-linux-x86-64.so.2
    [ -e "$loader" ] && use "$program with its own libraries" "$loader" --library-path "$libs$LD_LIBRARY_PATH" "$program"
  done
done

echo "No ffmpeg of the system could be used. Container: ${container:-none}"
grep -h '^PRETTY_NAME' /run/host/etc/os-release /run/host/os-release /etc/os-release
ls -d /run/host /run/host/* /run/host/usr/bin/ff*
finish 127
)SCRIPT";
            std::erase(text, '\r'); // in case this file was checked out with Windows' line ends

            std::ofstream file(m_script, std::ios::binary);
            file << text;
            if (!file.flush()) return false;
        }

        int size = MultiByteToWideChar(CP_UTF8, 0, script.c_str(), -1, nullptr, 0);
        std::wstring command(static_cast<size_t>(size), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, script.c_str(), -1, command.data(), size);
        command.resize(command.size() - 1);
        command = L"\"Z:\\bin\\sh\" \"" + command + L"\"";

        STARTUPINFOW startup = {};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process = {};
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, false, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) return false;
        if (process.hProcess) CloseHandle(process.hProcess);
        if (process.hThread) CloseHandle(process.hThread);
        return true;
    }

    bool ended() const {
        std::error_code ec;
        return std::filesystem::exists(m_done, ec);
    }

    // Its exit code, 0 is fine.
    int wait(std::chrono::seconds limit) {
        auto start = std::chrono::steady_clock::now();
        while (!ended()) {
            if (std::chrono::steady_clock::now() - start > limit) return 1;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }

        int code = 1;
        std::ifstream(m_done) >> code;
        std::error_code ec;
        std::filesystem::remove(m_done, ec);
        std::filesystem::remove(m_script, ec);
        return code;
    }
};

#endif
