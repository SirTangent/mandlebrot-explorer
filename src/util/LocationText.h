#pragma once

#include <string>
#include <string_view>

namespace mex {

// A location as text. Decimal strings rather than numbers, because a deep-zoom
// centre does not survive a round trip through double (design review §10 P2).
struct LocationValues {
    std::wstring real;
    std::wstring imag;
    std::wstring magnification;
    int iterations = 0;
};

// The clipboard form: readable, and readable back. Copying a location and
// pasting it somewhere else -- a note, a message, this dialog -- is the only way
// a deep zoom is ever found twice.
//
//   re = -0.743643887037158704752191506114774
//   im = 0.131825904205311970493132056385139
//   mag = 1.000000e+30
//   iter = 100000
std::wstring formatLocationText(const LocationValues& values);

// Reads back anything formatLocationText produces. Deliberately tolerant, since
// text that has been through a chat window or an email arrives with the
// whitespace rearranged and sometimes only partly selected:
//
//   - `re`/`real`, `im`/`imag`/`imaginary`, `mag`/`magnification`/`zoom`,
//     `iter`/`iters`/`iterations`, separated by `=` or `:`
//   - the `--goto=<re>,<im>,<mag>[,<iter>]` command line form
//   - a bare `<re>,<im>,<mag>[,<iter>]` list
//   - any mixture, in any order, with unknown lines ignored
//
// Returns false unless a centre was found; magnification and iterations are left
// untouched when absent, so a partial paste keeps the current view's values.
bool parseLocationText(std::wstring_view text, LocationValues& values);

}  // namespace mex
