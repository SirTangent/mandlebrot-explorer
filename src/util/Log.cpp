#include "util/Log.h"

#include <windows.h>

#include <cstdio>
#include <mutex>
#include <string>

namespace mex::log {
namespace {

std::mutex g_mutex;
FILE* g_file = nullptr;
bool g_consoleAttached = false;
int g_validationErrors = 0;

std::wstring logFilePath() {
    wchar_t buffer[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    std::wstring path(buffer, length);
    const size_t slash = path.find_last_of(L'\\');
    if (slash != std::wstring::npos) {
        path.resize(slash + 1);
    } else {
        path.clear();
    }
    path += L"mandelbrot-explorer.log";
    return path;
}

const char* levelTag(Level level) {
    switch (level) {
        case Level::Warn:  return "WARN ";
        case Level::Error: return "ERROR";
        case Level::Info:
        default:           return "info ";
    }
}

}  // namespace

void init(bool attachParentConsole) {
    std::lock_guard lock(g_mutex);

    if (attachParentConsole && AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* dummy = nullptr;
        freopen_s(&dummy, "CONOUT$", "w", stdout);
        freopen_s(&dummy, "CONOUT$", "w", stderr);
        g_consoleAttached = true;
    }

    const std::wstring path = logFilePath();
    _wfopen_s(&g_file, path.c_str(), L"w");
}

void shutdown() {
    std::lock_guard lock(g_mutex);
    if (g_file) {
        std::fclose(g_file);
        g_file = nullptr;
    }
    if (g_consoleAttached) {
        FreeConsole();
        g_consoleAttached = false;
    }
}

void writeRaw(Level level, std::string_view message) {
    std::lock_guard lock(g_mutex);

    const std::string line = std::format("[{}] {}\n", levelTag(level), message);

    OutputDebugStringA(line.c_str());
    if (g_file) {
        std::fwrite(line.data(), 1, line.size(), g_file);
        std::fflush(g_file);
    }
    if (g_consoleAttached) {
        std::fwrite(line.data(), 1, line.size(), level == Level::Info ? stdout : stderr);
        std::fflush(level == Level::Info ? stdout : stderr);
    }
}

void noteValidationError() {
    std::lock_guard lock(g_mutex);
    ++g_validationErrors;
}

int validationErrorCount() {
    std::lock_guard lock(g_mutex);
    return g_validationErrors;
}

}  // namespace mex::log
