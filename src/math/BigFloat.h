#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mex {

// Fixed-point arbitrary-precision real number.
//
//   value = sign * (SUM limbs[i] * 2^(64*i)) / 2^(64*(limbCount-1))
//
// The most significant limb is the integer part, so the representable magnitude
// is < 2^64 -- far beyond the |z| <= 16 the Mandelbrot iteration needs -- and
// every extra limb buys 64 more fractional bits. Fixed point (rather than
// floating) keeps addition exact at the view scale, which is what the reference
// orbit and the viewport centre both require.
//
// Limbs are little-endian: limbs[0] is the least significant.
class BigFloat {
public:
    static constexpr int kBitsPerLimb = 64;
    static constexpr int kMinLimbs = 2;

    BigFloat() = default;
    explicit BigFloat(int limbCount);

    static BigFloat fromDouble(double value, int limbCount);
    // Accepts optional sign, decimal digits with an optional point, and an
    // optional e-notation exponent. Returns zero for malformed input.
    static BigFloat fromString(std::string_view text, int limbCount);

    int limbCount() const { return static_cast<int>(limbs_.size()); }
    int fractionBits() const { return (limbCount() - 1) * kBitsPerLimb; }
    int sign() const { return sign_; }
    bool isZero() const { return sign_ == 0; }

    // Adds or removes fractional limbs, preserving the represented value where
    // the new precision allows.
    void setLimbCount(int limbCount);

    double toDouble() const;
    std::string toString(int fractionDigits) const;

    BigFloat& operator+=(const BigFloat& rhs);
    BigFloat& operator-=(const BigFloat& rhs);
    BigFloat& operator*=(const BigFloat& rhs);
    BigFloat operator-() const;

    friend BigFloat operator+(BigFloat lhs, const BigFloat& rhs) { return lhs += rhs; }
    friend BigFloat operator-(BigFloat lhs, const BigFloat& rhs) { return lhs -= rhs; }
    friend BigFloat operator*(BigFloat lhs, const BigFloat& rhs) { return lhs *= rhs; }

    // -1, 0 or +1 by signed value.
    int compare(const BigFloat& rhs) const;

    friend bool operator==(const BigFloat& a, const BigFloat& b) { return a.compare(b) == 0; }
    friend bool operator<(const BigFloat& a, const BigFloat& b) { return a.compare(b) < 0; }
    friend bool operator>(const BigFloat& a, const BigFloat& b) { return a.compare(b) > 0; }

private:
    void setZero();
    static int compareMagnitude(const std::vector<uint64_t>& a, const std::vector<uint64_t>& b);
    static void addMagnitude(std::vector<uint64_t>& a, const std::vector<uint64_t>& b);
    static void subMagnitude(std::vector<uint64_t>& a, const std::vector<uint64_t>& b);

    int sign_ = 0;
    std::vector<uint64_t> limbs_ = std::vector<uint64_t>(kMinLimbs, 0);
};

}  // namespace mex
