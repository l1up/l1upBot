#ifdef GEODE_IS_WINDOWS

#pragma once
// Windows.h already brings the socket API (winsock.h); winsock2.h clashes with it.
#include <Windows.h>
#include <string>

#pragma comment(lib, "ws2_32")

namespace subprocess {

    struct PipeHandle {
        HANDLE handle = nullptr;

        void set_inherit(bool value) {
            if (handle) {
                SetHandleInformation(handle, HANDLE_FLAG_INHERIT, value * HANDLE_FLAG_INHERIT);
            }
        }

        void close() {
            if (handle) {
                CloseHandle(handle);
                handle = nullptr;
            }
        }
    };

    struct PipePair {
        PipeHandle m_read;
        PipeHandle m_write;

        static PipePair create(bool inheritable) {
            SECURITY_ATTRIBUTES security = {};
            security.nLength = sizeof(security);
            security.bInheritHandle = inheritable;
            HANDLE read, write;
            CreatePipe(&read, &write, &security, 16 << 20); // room for a frame or two
            return { { read }, { write } };
        }

        // False once the program doesn't take any more, because it ended.
        bool write(const void* const data, size_t size) {
            // In pieces, Wine is a good deal slower with a whole frame at once.
            auto* from = static_cast<const char*>(data);
            while (size > 0) {
                DWORD written = 0;
                if (!WriteFile(m_write.handle, from, static_cast<DWORD>(size < 65536 ? size : 65536), &written, nullptr) || written == 0) return false;
                from += written;
                size -= written;
            }
            return true;
        }

        void close() {
            m_read.close();
            m_write.close();
        }
    };

    class Popen {
    public:
        PipePair m_stdin;
        PROCESS_INFORMATION m_proc_info{};
    public:
        Popen() {}
        // Runs without a window. What the program prints goes to the end of `log`.
        Popen(const std::string& command, const std::wstring& log) {
            STARTUPINFOW start_info = {};

            SECURITY_ATTRIBUTES security = {};
            security.nLength = sizeof(security);
            security.bInheritHandle = true;

            PipeHandle output = { CreateFileW(log.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr) };
            if (output.handle == INVALID_HANDLE_VALUE)
                output.handle = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, 0, nullptr);
            if (output.handle == INVALID_HANDLE_VALUE) output.handle = nullptr;

            start_info.cb = sizeof(start_info);
            start_info.hStdOutput = output.handle;
            start_info.hStdError = output.handle;
            start_info.dwFlags |= STARTF_USESTDHANDLES;

            m_stdin = PipePair::create(true);
            start_info.hStdInput = m_stdin.m_read.handle;
            m_stdin.m_write.set_inherit(false);

            auto size = MultiByteToWideChar(CP_UTF8, 0, command.c_str(), -1, nullptr, 0);
            auto buffer = new wchar_t[size];
            MultiByteToWideChar(CP_UTF8, 0, command.c_str(), -1, buffer, size);

            CreateProcessW(nullptr, buffer, nullptr, nullptr, true, CREATE_NO_WINDOW, nullptr, nullptr, &start_info, &m_proc_info);

            delete[] buffer;

            m_stdin.m_read.close();
            output.close();
        }

        int wait() {
            WaitForSingleObject(m_proc_info.hProcess, INFINITE);
            DWORD exit_code = 1; // it never started
            GetExitCodeProcess(m_proc_info.hProcess, &exit_code);
            return exit_code;
        }

        int close(bool should_wait = true) {
            int exit_code = 0;
            m_stdin.close();
            if (should_wait) exit_code = wait();
            CloseHandle(m_proc_info.hProcess);
            CloseHandle(m_proc_info.hThread);
            return exit_code;
        }
    };

    inline bool isWine() {
        HMODULE module = GetModuleHandleW(L"ntdll.dll");
        return module && GetProcAddress(module, "wine_get_version");
    }

    // Hands data to a program on this computer through a local connection. Under Wine
    // that is more than twice as fast as a pipe, where everything takes a detour.
    class Connection {
        SOCKET m_listener = INVALID_SOCKET;
        SOCKET m_socket = INVALID_SOCKET;
        int m_port = 0;
        bool m_started = false;

        static void closeSocket(SOCKET& socket) {
            if (socket != INVALID_SOCKET) closesocket(socket);
            socket = INVALID_SOCKET;
        }

    public:
        Connection() = default;
        Connection(Connection const&) = delete;
        ~Connection() {
            close();
            if (m_started) WSACleanup();
        }

        bool open() const { return m_socket != INVALID_SOCKET; }
        int port() const { return m_port; }

        bool listen() {
            WSADATA data;
            m_started = m_started || WSAStartup(MAKEWORD(2, 2), &data) == 0;
            if (!m_started) return false;

            m_listener = socket(AF_INET, SOCK_STREAM, 0);
            if (m_listener == INVALID_SOCKET) return false;
            SetHandleInformation(reinterpret_cast<HANDLE>(m_listener), HANDLE_FLAG_INHERIT, 0);

            int buffer = 4 << 20;
            setsockopt(m_listener, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<char const*>(&buffer), sizeof(buffer));

            sockaddr_in address = {}; // any free port, only for this computer
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            int size = sizeof(address);

            if (bind(m_listener, reinterpret_cast<sockaddr*>(&address), size) != 0 || ::listen(m_listener, 1) != 0
                || getsockname(m_listener, reinterpret_cast<sockaddr*>(&address), &size) != 0) {
                closeSocket(m_listener);
                return false;
            }
            m_port = ntohs(address.sin_port);
            return true;
        }

        // False if the program ends, or takes forever, without having connected.
        bool accept(HANDLE process) {
            for (int i = 0; i < 300 && !open(); i++) {
                fd_set waiting = {};
                waiting.fd_count = 1;
                waiting.fd_array[0] = m_listener;
                timeval time = { 0, 100000 };

                if (select(0, &waiting, nullptr, nullptr, &time) > 0) m_socket = ::accept(m_listener, nullptr, nullptr);
                else if (WaitForSingleObject(process, 0) != WAIT_TIMEOUT) break;
            }
            closeSocket(m_listener);
            if (!open()) return false;

            SetHandleInformation(reinterpret_cast<HANDLE>(m_socket), HANDLE_FLAG_INHERIT, 0);
            return true;
        }

        bool write(const void* data, size_t size) {
            auto* from = static_cast<const char*>(data);
            while (size > 0) {
                int sent = send(m_socket, from, static_cast<int>(size < 262144 ? size : 262144), 0);
                if (sent <= 0) return false;
                from += sent;
                size -= static_cast<size_t>(sent);
            }
            return true;
        }

        void close() {
            if (open()) shutdown(m_socket, 1); // nothing more comes, what was sent still arrives
            closeSocket(m_socket);
            closeSocket(m_listener);
        }
    };
}

#endif