#ifdef GEODE_IS_WINDOWS

#pragma once
#include <Windows.h>
#include <string>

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

        void write(const void* const data, size_t size) {
            // In pieces, Wine is a good deal slower with a whole frame at once.
            auto* from = static_cast<const char*>(data);
            while (size > 0) {
                DWORD written = 0;
                if (!WriteFile(m_write.handle, from, static_cast<DWORD>(size < 65536 ? size : 65536), &written, nullptr) || written == 0) return;
                from += written;
                size -= written;
            }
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
}

#endif