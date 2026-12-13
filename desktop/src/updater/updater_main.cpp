#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

bool copyFileWithRetry(const fs::path& src, const fs::path& dst) {
    std::error_code ec;
    fs::create_directories(dst.parent_path(), ec);
    for (int attempt = 0; attempt < 20; ++attempt) {
        if (CopyFileW(src.c_str(), dst.c_str(), FALSE) != 0) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    return false;
}

bool copyTree(const fs::path& stagingRoot, const fs::path& targetRoot) {
    std::error_code ec;
    if (!fs::exists(stagingRoot, ec) || !fs::is_directory(stagingRoot, ec)) {
        return false;
    }
    bool allOk = true;
    for (const auto& entry : fs::recursive_directory_iterator(stagingRoot, ec)) {
        if (ec) break;
        const fs::path rel = fs::relative(entry.path(), stagingRoot, ec);
        if (ec) continue;
        const fs::path dst = targetRoot / rel;
        if (entry.is_directory(ec)) {
            fs::create_directories(dst, ec);
        } else if (entry.is_regular_file(ec)) {
            if (!copyFileWithRetry(entry.path(), dst)) {
                allOk = false;
            }
        }
    }
    return allOk;
}

void relaunchApp(const std::wstring& exePath) {
    if (exePath.empty()) return;
    std::wstring cmdLine = L"\"" + exePath + L"\"";
    std::vector<wchar_t> buf(cmdLine.begin(), cmdLine.end());
    buf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exePath.c_str(), buf.data(), nullptr, nullptr, FALSE,
                       0, nullptr, nullptr, &si, &pi) != 0) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;

    DWORD pid = 0;
    std::wstring staging;
    std::wstring target;
    std::wstring relaunch;

    for (int i = 1; i + 1 < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--pid") {
            pid = static_cast<DWORD>(std::wcstoul(argv[++i], nullptr, 10));
        } else if (arg == L"--staging") {
            staging = argv[++i];
        } else if (arg == L"--target") {
            target = argv[++i];
        } else if (arg == L"--relaunch") {
            relaunch = argv[++i];
        }
    }
    LocalFree(argv);

    if (staging.empty() || target.empty()) {
        return 2;
    }

    if (pid != 0) {
        HANDLE hProc = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (hProc) {
            WaitForSingleObject(hProc, 15000);
            CloseHandle(hProc);
        }
        // Small grace period for OS to release DLL file handles
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }

    copyTree(fs::path(staging), fs::path(target));

    std::error_code ec;
    fs::remove_all(fs::path(staging), ec);

    relaunchApp(relaunch);
    return 0;
}

#else

int main() {
    return 0;
}

#endif
