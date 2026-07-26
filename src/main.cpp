#include <windows.h>

#include <shellapi.h>  // CommandLineToArgvW; not pulled in by WIN32_LEAN_AND_MEAN.

#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "app/Application.h"
#include "util/Log.h"

namespace {

// The command line only ever carries ASCII paths and numbers here; anything
// else is dropped rather than mangled through the active code page.
std::string narrowAscii(std::wstring_view text) {
    std::string result;
    result.reserve(text.size());
    for (wchar_t c : text) {
        if (c < 128) {
            result.push_back(static_cast<char>(c));
        }
    }
    return result;
}

mex::AppOptions parseCommandLine(bool& attachConsole) {
    mex::AppOptions options;
    attachConsole = false;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        return options;
    }

    for (int i = 1; i < argc; ++i) {
        const std::wstring_view arg = argv[i];
        if (arg.starts_with(L"--selftest")) {
            options.selfTest = true;
            attachConsole = true;
            const size_t equals = arg.find(L'=');
            if (equals != std::wstring_view::npos) {
                const int frames = _wtoi(std::wstring(arg.substr(equals + 1)).c_str());
                if (frames > 0) {
                    options.selfTestFrames = static_cast<uint32_t>(frames);
                }
            }
        } else if (arg.starts_with(L"--goto=")) {
            // --goto=<real>,<imag>,<magnification>[,<iterations>]
            const std::wstring payload(arg.substr(7));
            std::vector<std::string> fields;
            std::string current;
            for (wchar_t c : payload) {
                if (c == L',') {
                    fields.push_back(current);
                    current.clear();
                } else if (c < 128) {
                    current.push_back(static_cast<char>(c));
                }
            }
            fields.push_back(current);

            if (fields.size() >= 3) {
                options.hasStartLocation = true;
                options.startReal = fields[0];
                options.startImag = fields[1];
                options.startMagnification = std::strtod(fields[2].c_str(), nullptr);
                if (fields.size() >= 4) {
                    options.startIterations = std::atoi(fields[3].c_str());
                }
            }
        } else if (arg.starts_with(L"--capture=")) {
            options.capturePath = narrowAscii(arg.substr(10));
            attachConsole = true;
        } else if (arg.starts_with(L"--capture-window=")) {
            options.captureWindowPath = narrowAscii(arg.substr(17));
            attachConsole = true;
        } else if (arg.starts_with(L"--capture-dialog=")) {
            options.captureDialogPath = narrowAscii(arg.substr(17));
            attachConsole = true;
        } else if (arg == L"--console") {
            attachConsole = true;
        }
    }

    LocalFree(argv);
    return options;
}

}  // namespace

int APIENTRY wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int showCommand) {
    bool attachConsole = false;
    const mex::AppOptions options = parseCommandLine(attachConsole);

    mex::log::init(attachConsole);
    mex::log::info("Mandelbrot Explorer starting (selftest={})", options.selfTest ? "yes" : "no");

    mex::Application app;
    const int exitCode = app.run(instance, options.selfTest ? SW_SHOWNOACTIVATE : showCommand,
                                 options);

    mex::log::info("Exit code {}", exitCode);
    mex::log::shutdown();
    return exitCode;
}
