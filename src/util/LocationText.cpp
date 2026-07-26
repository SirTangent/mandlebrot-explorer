#include "util/LocationText.h"

#include <cwchar>
#include <cwctype>
#include <vector>

namespace mex {
namespace {

std::wstring_view trim(std::wstring_view text) {
    while (!text.empty() && std::iswspace(static_cast<wint_t>(text.front()))) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::iswspace(static_cast<wint_t>(text.back()))) {
        text.remove_suffix(1);
    }
    return text;
}

std::wstring toLower(std::wstring_view text) {
    std::wstring result(text);
    for (wchar_t& c : result) {
        c = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(c)));
    }
    return result;
}

// Field order matches the comma-separated forms: real, imag, magnification,
// iterations.
int fieldIndexFor(std::wstring_view key) {
    if (key == L"re" || key == L"real") {
        return 0;
    }
    if (key == L"im" || key == L"imag" || key == L"imaginary") {
        return 1;
    }
    if (key == L"mag" || key == L"magnification" || key == L"zoom") {
        return 2;
    }
    if (key == L"iter" || key == L"iters" || key == L"iterations" || key == L"maxiterations") {
        return 3;
    }
    return -1;
}

bool isGotoKey(std::wstring_view key) {
    return key == L"goto" || key == L"--goto" || key == L"-goto";
}

struct Assigned {
    bool real = false;
    bool imag = false;
};

void assignField(LocationValues& values, int index, std::wstring_view value, Assigned& assigned) {
    const std::wstring_view trimmed = trim(value);
    if (trimmed.empty()) {
        return;
    }
    switch (index) {
        case 0:
            values.real.assign(trimmed);
            assigned.real = true;
            break;
        case 1:
            values.imag.assign(trimmed);
            assigned.imag = true;
            break;
        case 2:
            values.magnification.assign(trimmed);
            break;
        case 3: {
            const std::wstring text(trimmed);
            const long parsed = std::wcstol(text.c_str(), nullptr, 10);
            if (parsed > 0) {
                values.iterations = static_cast<int>(parsed);
            }
            break;
        }
        default:
            break;
    }
}

// Splits `<re>,<im>,<mag>[,<iter>]` and assigns positionally.
void assignCommaList(LocationValues& values, std::wstring_view list, Assigned& assigned) {
    int index = 0;
    size_t start = 0;
    while (start <= list.size() && index < 4) {
        const size_t comma = list.find(L',', start);
        const size_t end = comma == std::wstring_view::npos ? list.size() : comma;
        assignField(values, index, list.substr(start, end - start), assigned);
        ++index;
        if (comma == std::wstring_view::npos) {
            break;
        }
        start = comma + 1;
    }
}

}  // namespace

std::wstring formatLocationText(const LocationValues& values) {
    std::wstring text;
    text += L"re = " + values.real + L"\r\n";
    text += L"im = " + values.imag + L"\r\n";
    text += L"mag = " + values.magnification + L"\r\n";
    text += L"iter = " + std::to_wstring(values.iterations) + L"\r\n";
    return text;
}

bool parseLocationText(std::wstring_view text, LocationValues& values) {
    LocationValues parsed = values;
    Assigned assigned;

    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find_first_of(L"\r\n", start);
        if (end == std::wstring_view::npos) {
            end = text.size();
        }
        const std::wstring_view line = trim(text.substr(start, end - start));
        start = end + 1;
        if (line.empty()) {
            continue;
        }

        const size_t separator = line.find_first_of(L"=:");
        if (separator == std::wstring_view::npos) {
            // No key at all: a bare comma list is the only thing this can be.
            if (line.find(L',') != std::wstring_view::npos) {
                assignCommaList(parsed, line, assigned);
            }
            continue;
        }

        const std::wstring key = toLower(trim(line.substr(0, separator)));
        const std::wstring_view value = line.substr(separator + 1);
        if (isGotoKey(key)) {
            assignCommaList(parsed, trim(value), assigned);
            continue;
        }
        const int index = fieldIndexFor(key);
        if (index >= 0) {
            assignField(parsed, index, value, assigned);
        }
    }

    if (!assigned.real || !assigned.imag) {
        return false;
    }
    values = std::move(parsed);
    return true;
}

}  // namespace mex
