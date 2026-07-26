// Location text codec. The format exists so a deep zoom can be copied out and
// pasted back, so the property that matters is that parse undoes format exactly
// -- including the hundred-odd digits a deep centre needs, which must survive as
// text rather than going through a double.

#include "util/LocationText.h"

#include <cstdio>
#include <string>

namespace {

int failures = 0;
int checks = 0;

void check(bool condition, const std::string& what) {
    ++checks;
    if (!condition) {
        ++failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

mex::LocationValues sample() {
    mex::LocationValues values;
    values.real = L"-0.743643887037158704752191506114774";
    values.imag = L"0.131825904205311970493132056385139";
    values.magnification = L"1.000000e+30";
    values.iterations = 100000;
    return values;
}

bool same(const mex::LocationValues& a, const mex::LocationValues& b) {
    return a.real == b.real && a.imag == b.imag && a.magnification == b.magnification &&
           a.iterations == b.iterations;
}

void testRoundTrip() {
    const mex::LocationValues original = sample();
    mex::LocationValues parsed;
    check(mex::parseLocationText(mex::formatLocationText(original), parsed),
          "formatted text parses");
    check(same(original, parsed), "format then parse is the identity");

    // Formatting twice through a parse must also be stable.
    check(mex::formatLocationText(parsed) == mex::formatLocationText(original),
          "the text form is stable across a round trip");
}

void testDeepPrecisionSurvives() {
    // 120 fraction digits: far past what a double could hold, which is the whole
    // reason the format is text.
    mex::LocationValues original;
    original.real = L"-0.7436438870371587047521915061147743151797819477056642"
                    L"7607893130530857042072396009150256772368447178744264";
    original.imag = L"0.1318259042053119704931320563851387781499744536943126"
                    L"46806816003569569444723044570331689940750174964981606";
    original.magnification = L"1.000000e+120";
    original.iterations = 250000;

    mex::LocationValues parsed;
    check(mex::parseLocationText(mex::formatLocationText(original), parsed), "deep text parses");
    check(parsed.real == original.real, "a 100+ digit real part survives verbatim");
    check(parsed.imag == original.imag, "a 100+ digit imaginary part survives verbatim");
    check(parsed.real.size() > 100, "the test really is using a long centre");
}

void testTolerantForms() {
    const struct {
        const wchar_t* text;
        const char* what;
    } cases[] = {
        {L"re = -0.5\r\nim = 0.25\r\nmag = 1e6\r\niter = 900\r\n", "the canonical form"},
        {L"re = -0.5\nim = 0.25\nmag = 1e6\niter = 900\n", "unix line endings"},
        {L"real: -0.5\nimaginary: 0.25\nzoom: 1e6\niterations: 900", "long keys with colons"},
        {L"RE = -0.5\nIM = 0.25\nMAG = 1e6\nITER = 900", "upper case keys"},
        {L"   re   =   -0.5   \n   im   =  0.25 \n mag = 1e6 \n iter = 900 ", "loose whitespace"},
        {L"mag = 1e6\niter = 900\nre = -0.5\nim = 0.25", "fields out of order"},
        {L"--goto=-0.5,0.25,1e6,900", "the command line form"},
        {L"-0.5,0.25,1e6,900", "a bare comma list"},
        {L"here is the spot:\nre = -0.5\nim = 0.25\nmag = 1e6\niter = 900\nnice one",
         "surrounded by prose"},
    };

    for (const auto& entry : cases) {
        mex::LocationValues parsed;
        const bool ok = mex::parseLocationText(entry.text, parsed);
        check(ok, std::string("parses ") + entry.what);
        if (!ok) {
            continue;
        }
        check(parsed.real == L"-0.5", std::string("real part from ") + entry.what);
        check(parsed.imag == L"0.25", std::string("imaginary part from ") + entry.what);
        check(parsed.magnification == L"1e6", std::string("magnification from ") + entry.what);
        check(parsed.iterations == 900, std::string("iterations from ") + entry.what);
    }
}

void testPartialPasteKeepsCurrentValues() {
    // Selecting only the coordinates is a normal thing to do; the zoom and
    // iteration count already in the dialog should stay.
    mex::LocationValues values;
    values.magnification = L"1.000000e+30";
    values.iterations = 100000;

    check(mex::parseLocationText(L"re = -0.5\r\nim = 0.25\r\n", values), "a partial paste parses");
    check(values.real == L"-0.5", "the pasted centre is taken");
    check(values.magnification == L"1.000000e+30", "the untouched magnification is kept");
    check(values.iterations == 100000, "the untouched iteration count is kept");
}

void testRejectsNonLocations() {
    const wchar_t* rejected[] = {
        L"",
        L"not a location at all",
        L"mag = 1e6\niter = 900",       // no centre
        L"re = -0.5",                   // half a centre
        L"subject: re: your message",   // a mail header, not a coordinate
    };
    for (const wchar_t* text : rejected) {
        mex::LocationValues values;
        check(!mex::parseLocationText(text, values), "rejects text with no usable centre");
    }

    // A rejected parse must not have disturbed the caller's values.
    mex::LocationValues untouched = sample();
    const mex::LocationValues before = untouched;
    check(!mex::parseLocationText(L"nothing here", untouched), "rejects junk");
    check(same(before, untouched), "a failed parse leaves the target alone");
}

}  // namespace

int main() {
    testRoundTrip();
    testDeepPrecisionSurvives();
    testTolerantForms();
    testPartialPasteKeepsCurrentValues();
    testRejectsNonLocations();

    std::printf("%d checks, %d failure(s)\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
