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

    // Uses the first ffmpeg that can encode with `codec`: one next to ffmpeg.exe, one in
    // the usual places, or the system's own from inside Steam's container.
    bool start(std::string const& codec, std::filesystem::path const& folder, std::string const& args, std::filesystem::path const& log) {
        std::error_code ec;
        std::filesystem::remove(m_done, ec);

        std::string script = unixPath(m_script), done = unixPath(m_done);
        if (script.empty() || done.empty()) return false;
        {
            std::ofstream file(m_script, std::ios::binary);
            file << "#!/bin/sh\n"
                "unset LD_PRELOAD\n"
                "PATH=\"$PATH:/usr/local/bin:/usr/bin:/bin\"\n"
                "log=" << quote(unixPath(log)) << "\n"
                "done=" << quote(done) << "\n"
                "exec >>\"$log\" 2>&1\n"
                "finish() { echo \"$1\" > \"$done.new\"; mv \"$done.new\" \"$done\"; exit; }\n"
                "use() {\n"
                "  command -v \"$1\" >/dev/null || return\n"
                "  echo \"Trying $*\"\n"
                "  \"$@\" -nostdin -v error -f lavfi -i color=size=640x360:rate=60:duration=0.1 -pix_fmt yuv420p -c:v " << quote(codec) << " -f null - || return\n"
                "  : > \"$log\"\n"
                "  echo \"Using $*\"\n"
                "  \"$@\" -nostdin" << quoteAll(args) << "\n"
                "  finish $?\n"
                "}\n"
                "use " << quote(unixPath(folder / "ffmpeg")) << "\n"
                "use ffmpeg\n"
                "use \"$HOME/.local/bin/ffmpeg\"\n"
                "host=/run/host/usr\n"
                "libs=\n"
                "for dir in lib64 lib/x86_64-linux-gnu lib; do\n"
                "  for sub in '' /nvidia /nvidia/current /pulseaudio /blas /lapack; do libs=\"$libs$host/$dir$sub:\"; done\n"
                "done\n"
                "use $host/bin/ffmpeg\n"
                "use $host/local/bin/ffmpeg\n"
                "for loader in $host/lib64 $host/lib/x86_64-linux-gnu $host/lib /run/host/lib64; do\n"
                "  loader=$loader/ld-linux-x86-64.so.2\n"
                "  [ -e \"$loader\" ] || continue\n"
                "  for program in $host/bin/ffmpeg $host/local/bin/ffmpeg; do\n"
                "    [ -e \"$program\" ] && use \"$loader\" --library-path \"$libs$LD_LIBRARY_PATH\" \"$program\"\n"
                "  done\n"
                "  break\n"
                "done\n"
                "echo 'No ffmpeg of the system could be used'\n"
                "finish 127\n";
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
