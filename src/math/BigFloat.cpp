#include "math/BigFloat.h"

#include <intrin.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace mex {
namespace {

constexpr double kTwoPow64 = 18446744073709551616.0;

// Multiplies the magnitude in place by a small value, returning the carry out of
// the top limb. Used to walk out decimal digits.
uint64_t multiplyBySmall(std::vector<uint64_t>& value, uint64_t multiplier) {
    uint64_t carry = 0;
    for (uint64_t& limb : value) {
        uint64_t high = 0;
        uint64_t low = _umul128(limb, multiplier, &high);
        const unsigned char overflow = _addcarry_u64(0, low, carry, &low);
        high += overflow;
        limb = low;
        carry = high;
    }
    return carry;
}

// Divides the magnitude in place by a small value (< 2^32), returning the
// remainder. Works on 32-bit halves so no 128-bit division is needed.
uint64_t divideBySmall(std::vector<uint64_t>& value, uint64_t divisor) {
    uint64_t remainder = 0;
    for (size_t i = value.size(); i-- > 0;) {
        uint64_t current = (remainder << 32) | (value[i] >> 32);
        const uint64_t high = current / divisor;
        remainder = current % divisor;

        current = (remainder << 32) | (value[i] & 0xFFFFFFFFull);
        const uint64_t low = current / divisor;
        remainder = current % divisor;

        value[i] = (high << 32) | low;
    }
    return remainder;
}

}  // namespace

BigFloat::BigFloat(int limbCount)
    : limbs_(static_cast<size_t>(std::max(limbCount, kMinLimbs)), 0) {}

void BigFloat::setZero() {
    sign_ = 0;
    std::fill(limbs_.begin(), limbs_.end(), 0ull);
}

void BigFloat::setLimbCount(int limbCount) {
    const int target = std::max(limbCount, kMinLimbs);
    const int current = this->limbCount();
    if (target == current) {
        return;
    }
    if (target > current) {
        // More fractional limbs: the existing limbs keep their weight relative
        // to the top, so the new ones are inserted at the bottom.
        limbs_.insert(limbs_.begin(), static_cast<size_t>(target - current), 0ull);
    } else {
        limbs_.erase(limbs_.begin(), limbs_.begin() + (current - target));
        if (std::all_of(limbs_.begin(), limbs_.end(), [](uint64_t l) { return l == 0; })) {
            sign_ = 0;
        }
    }
}

BigFloat BigFloat::fromDouble(double value, int limbCount) {
    BigFloat result(limbCount);
    if (value == 0.0 || !std::isfinite(value)) {
        return result;
    }
    result.sign_ = value < 0.0 ? -1 : 1;

    double magnitude = std::abs(value);
    double integerPart = std::floor(magnitude);
    if (integerPart >= kTwoPow64) {
        // Out of range for this representation; saturate rather than wrap.
        integerPart = kTwoPow64 - 1.0;
    }
    result.limbs_.back() = static_cast<uint64_t>(integerPart);

    double fraction = magnitude - integerPart;
    for (int i = result.limbCount() - 2; i >= 0 && fraction > 0.0; --i) {
        fraction *= kTwoPow64;
        const double limbValue = std::floor(fraction);
        result.limbs_[static_cast<size_t>(i)] = static_cast<uint64_t>(limbValue);
        fraction -= limbValue;
    }

    if (std::all_of(result.limbs_.begin(), result.limbs_.end(),
                    [](uint64_t l) { return l == 0; })) {
        result.sign_ = 0;
    }
    return result;
}

BigFloat BigFloat::fromString(std::string_view text, int limbCount) {
    BigFloat result(limbCount);

    size_t index = 0;
    while (index < text.size() && (text[index] == ' ' || text[index] == '\t')) {
        ++index;
    }

    int sign = 1;
    if (index < text.size() && (text[index] == '+' || text[index] == '-')) {
        sign = text[index] == '-' ? -1 : 1;
        ++index;
    }

    std::string digits;
    int pointPosition = -1;
    for (; index < text.size(); ++index) {
        const char c = text[index];
        if (c >= '0' && c <= '9') {
            digits.push_back(c);
        } else if (c == '.' && pointPosition < 0) {
            pointPosition = static_cast<int>(digits.size());
        } else {
            break;
        }
    }
    if (digits.empty()) {
        return result;
    }
    if (pointPosition < 0) {
        pointPosition = static_cast<int>(digits.size());
    }

    if (index < text.size() && (text[index] == 'e' || text[index] == 'E')) {
        ++index;
        int exponentSign = 1;
        if (index < text.size() && (text[index] == '+' || text[index] == '-')) {
            exponentSign = text[index] == '-' ? -1 : 1;
            ++index;
        }
        int exponent = 0;
        while (index < text.size() && text[index] >= '0' && text[index] <= '9') {
            exponent = exponent * 10 + (text[index] - '0');
            if (exponent > 100000) {
                break;  // Absurd exponent; clamp rather than overflow.
            }
            ++index;
        }
        pointPosition += exponentSign * exponent;
    }

    // Split the digit string at the (possibly shifted) decimal point.
    std::string integerDigits;
    std::string fractionDigits;
    if (pointPosition <= 0) {
        integerDigits = "0";
        fractionDigits.assign(static_cast<size_t>(-pointPosition), '0');
        fractionDigits += digits;
    } else if (static_cast<size_t>(pointPosition) >= digits.size()) {
        integerDigits = digits;
        integerDigits.append(static_cast<size_t>(pointPosition) - digits.size(), '0');
    } else {
        integerDigits = digits.substr(0, static_cast<size_t>(pointPosition));
        fractionDigits = digits.substr(static_cast<size_t>(pointPosition));
    }

    uint64_t integerValue = 0;
    for (char c : integerDigits) {
        if (integerValue > (UINT64_MAX - 9) / 10) {
            integerValue = UINT64_MAX;
            break;
        }
        integerValue = integerValue * 10 + static_cast<uint64_t>(c - '0');
    }
    result.limbs_.back() = integerValue;

    // Fraction, built back-to-front: f = (f + digit * BASE) / 10, where BASE is
    // the weight of the integer limb. Each step leaves the value below BASE.
    if (!fractionDigits.empty()) {
        std::vector<uint64_t> work(result.limbs_.size(), 0ull);
        const size_t topLimb = work.size() - 1;
        for (size_t i = fractionDigits.size(); i-- > 0;) {
            work[topLimb] = static_cast<uint64_t>(fractionDigits[i] - '0');
            divideBySmall(work, 10);
        }
        for (size_t i = 0; i < topLimb; ++i) {
            result.limbs_[i] = work[i];
        }
    }

    result.sign_ = sign;
    if (std::all_of(result.limbs_.begin(), result.limbs_.end(),
                    [](uint64_t l) { return l == 0; })) {
        result.sign_ = 0;
    }
    return result;
}

double BigFloat::toDouble() const {
    if (sign_ == 0) {
        return 0.0;
    }
    double accumulator = 0.0;
    double scale = 1.0;
    for (size_t i = limbs_.size(); i-- > 0;) {
        accumulator += static_cast<double>(limbs_[i]) * scale;
        scale *= 0x1p-64;
        if (scale < 1e-320) {
            break;  // Further limbs cannot affect a double.
        }
    }
    return sign_ < 0 ? -accumulator : accumulator;
}

std::string BigFloat::toString(int fractionDigits) const {
    const int digitsWanted = std::max(fractionDigits, 0);

    // One guard digit, then round to nearest. Without it a decimal that is not
    // exactly representable in binary -- which is most of them -- prints one
    // unit low in its last place, because every digit is produced by truncation.
    std::vector<uint64_t> fraction(limbs_.begin(), limbs_.end() - 1);
    std::string digits;
    digits.reserve(static_cast<size_t>(digitsWanted) + 1);
    for (int i = 0; i <= digitsWanted; ++i) {
        digits.push_back(static_cast<char>('0' + multiplyBySmall(fraction, 10)));
    }

    uint64_t integerPart = limbs_.back();
    const bool roundUp = digits.back() >= '5';
    digits.pop_back();

    if (roundUp) {
        size_t position = digits.size();
        while (position-- > 0) {
            if (digits[position] == '9') {
                digits[position] = '0';
            } else {
                ++digits[position];
                break;
            }
        }
        if (position == static_cast<size_t>(-1)) {
            ++integerPart;  // Carried past the decimal point.
        }
    }

    std::string out;
    if (sign_ < 0) {
        out.push_back('-');
    }
    out += std::to_string(integerPart);
    if (digitsWanted > 0) {
        out.push_back('.');
        out += digits;
    }
    return out;
}

int BigFloat::compareMagnitude(const std::vector<uint64_t>& a, const std::vector<uint64_t>& b) {
    for (size_t i = a.size(); i-- > 0;) {
        if (a[i] != b[i]) {
            return a[i] < b[i] ? -1 : 1;
        }
    }
    return 0;
}

void BigFloat::addMagnitude(std::vector<uint64_t>& a, const std::vector<uint64_t>& b) {
    unsigned char carry = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        carry = _addcarry_u64(carry, a[i], b[i], &a[i]);
    }
    // A carry out of the top limb means the integer part overflowed 2^64, which
    // cannot happen for the value ranges this type is used with.
}

void BigFloat::subMagnitude(std::vector<uint64_t>& a, const std::vector<uint64_t>& b) {
    unsigned char borrow = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        borrow = _subborrow_u64(borrow, a[i], b[i], &a[i]);
    }
}

BigFloat& BigFloat::operator+=(const BigFloat& rhs) {
    if (rhs.sign_ == 0) {
        return *this;
    }
    BigFloat other = rhs;
    const int limbs = std::max(limbCount(), other.limbCount());
    setLimbCount(limbs);
    other.setLimbCount(limbs);

    if (sign_ == 0) {
        limbs_ = other.limbs_;
        sign_ = other.sign_;
        return *this;
    }

    if (sign_ == other.sign_) {
        addMagnitude(limbs_, other.limbs_);
        return *this;
    }

    const int order = compareMagnitude(limbs_, other.limbs_);
    if (order == 0) {
        setZero();
    } else if (order > 0) {
        subMagnitude(limbs_, other.limbs_);
    } else {
        std::vector<uint64_t> result = other.limbs_;
        subMagnitude(result, limbs_);
        limbs_ = std::move(result);
        sign_ = other.sign_;
    }
    return *this;
}

BigFloat& BigFloat::operator-=(const BigFloat& rhs) {
    return *this += -rhs;
}

BigFloat BigFloat::operator-() const {
    BigFloat result = *this;
    result.sign_ = -result.sign_;
    return result;
}

BigFloat& BigFloat::operator*=(const BigFloat& rhs) {
    if (sign_ == 0 || rhs.sign_ == 0) {
        setZero();
        return *this;
    }
    BigFloat other = rhs;
    const int limbs = std::max(limbCount(), other.limbCount());
    setLimbCount(limbs);
    other.setLimbCount(limbs);

    const size_t n = static_cast<size_t>(limbs);
    std::vector<uint64_t> product(2 * n, 0ull);
    for (size_t i = 0; i < n; ++i) {
        uint64_t carry = 0;
        for (size_t j = 0; j < n; ++j) {
            uint64_t high = 0;
            uint64_t low = _umul128(limbs_[i], other.limbs_[j], &high);

            unsigned char overflow = _addcarry_u64(0, low, carry, &low);
            high += overflow;
            overflow = _addcarry_u64(0, product[i + j], low, &product[i + j]);
            high += overflow;

            carry = high;
        }
        for (size_t k = i + n; carry != 0 && k < product.size(); ++k) {
            carry = _addcarry_u64(0, product[k], carry, &product[k]);
        }
    }

    // The product carries scale 2^(-128*(n-1)); shifting down by (n-1) limbs
    // restores the 2^(-64*(n-1)) fixed point of the operands.
    for (size_t i = 0; i < n; ++i) {
        limbs_[i] = product[i + n - 1];
    }

    sign_ = sign_ * other.sign_;
    if (std::all_of(limbs_.begin(), limbs_.end(), [](uint64_t l) { return l == 0; })) {
        sign_ = 0;
    }
    return *this;
}

int BigFloat::compare(const BigFloat& rhs) const {
    if (sign_ != rhs.sign_) {
        return sign_ < rhs.sign_ ? -1 : 1;
    }
    if (sign_ == 0) {
        return 0;
    }
    BigFloat a = *this;
    BigFloat b = rhs;
    const int limbs = std::max(a.limbCount(), b.limbCount());
    a.setLimbCount(limbs);
    b.setLimbCount(limbs);

    const int order = compareMagnitude(a.limbs_, b.limbs_);
    return sign_ > 0 ? order : -order;
}

}  // namespace mex
