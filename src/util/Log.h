#pragma once

#include <format>
#include <string_view>
#include <utility>

namespace mex::log {

enum class Level { Info, Warn, Error };

// Opens the log file next to the executable. When attachParentConsole is set the
// process also adopts the launching console so output is visible from a shell.
void init(bool attachParentConsole);
void shutdown();

void writeRaw(Level level, std::string_view message);

// Validation-layer errors are counted separately so --selftest can fail on them.
void noteValidationError();
int validationErrorCount();

template <class... Args>
void info(std::format_string<Args...> fmt, Args&&... args) {
    writeRaw(Level::Info, std::format(fmt, std::forward<Args>(args)...));
}

template <class... Args>
void warn(std::format_string<Args...> fmt, Args&&... args) {
    writeRaw(Level::Warn, std::format(fmt, std::forward<Args>(args)...));
}

template <class... Args>
void error(std::format_string<Args...> fmt, Args&&... args) {
    writeRaw(Level::Error, std::format(fmt, std::forward<Args>(args)...));
}

}  // namespace mex::log
