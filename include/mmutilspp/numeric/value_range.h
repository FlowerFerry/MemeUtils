
#ifndef MMUPP_NUMERIC_VALUE_RANGE_H_INCLUDED
#define MMUPP_NUMERIC_VALUE_RANGE_H_INCLUDED

// <algorithm> declares functions named min and max. A user macro of the same
// name (for example from <windows.h>) would be expanded into those standard
// declarations, so push the macros aside before the includes and restore them
// after the last use. push_macro / pop_macro keep the original replacement
// list intact, which a plain name alias could not do.
#pragma push_macro("min")
#pragma push_macro("max")
#undef min
#undef max

#include <algorithm>
#include <limits>
#include <type_traits>
#include <utility>

namespace mmupp {
namespace numeric {

template <typename T>
class value_range;

// Saturating operations that also report whether a bound was clamped. The
// contract follows std::ckd_mul: the result is always written, and the return
// value says whether it is exact (true) or a clamp of an out-of-range value
// (false). Float types never saturate, so they always report true.
template <typename T>
bool try_multiply(const value_range<T>& a, const value_range<T>& b, value_range<T>& result) noexcept;

template <typename T>
bool try_add(const value_range<T>& a, const value_range<T>& b, value_range<T>& result) noexcept;

template <typename T>
bool try_subtract(const value_range<T>& a, const value_range<T>& b, value_range<T>& result) noexcept;

// Same contract as the three above, with one difference: a false return means the
// result must not be treated as an exact answer. That happens when the divisor
// range contains zero, in which case the result is a whole-line or half-line
// enclosure of a set that is unbounded or empty, or when a corner clamped on
// INT_MIN / -1.
template <typename T>
bool try_divide(const value_range<T>& a, const value_range<T>& b, value_range<T>& result) noexcept;

template <typename T>
class value_range {
public:
    constexpr value_range() noexcept : min_(0), max_(0) {}
    value_range(T min, T max) noexcept : min_(min), max_(max) 
    {
        if (min_ > max_) {
            std::swap(min_, max_);
        }
    }

    constexpr T min() const noexcept { return min_; }
    constexpr T max() const noexcept { return max_; }

    bool invalid() const noexcept { return min_ == max_ && min_ == 0; }

    bool contains(T value) const noexcept { 
        if (invalid()) 
            return true;
        return value >= min_ && value <= max_; 
    }

    bool contains_exclusive(T value) const noexcept 
    { 
        if (invalid()) 
            return true;
        return value > min_ && value < max_; 
    }

    void set_min(T min) noexcept { 
        if (invalid()) {
            max_ = std::numeric_limits<T>::max();
        }
        min_ = min; 
        if (min_ > max_) {
            std::swap(min_, max_);
        }
    }

    void set_max(T max) noexcept { 
        if (invalid()) {
            if constexpr (std::is_floating_point_v<T>)
                min_ = std::numeric_limits<T>::lowest();
            else
                min_ = std::numeric_limits<T>::min();
        }
        max_ = max; 
        if (min_ > max_) {
            std::swap(min_, max_);
        }
    }

    void set(T min, T max) noexcept { 
        min_ = min; max_ = max; 
        if (min_ > max_) {
            std::swap(min_, max_);
        }
    }

    template <typename U>
    void set(const value_range<U>& range) noexcept { 
        min_ = static_cast<T>(range.min()); 
        max_ = static_cast<T>(range.max()); 
        if (min_ > max_) {
            std::swap(min_, max_);
        }
    }

    constexpr void reset() noexcept { min_ = 0; max_ = 0; }

    // Declared explicitly so the implicit copy constructor is not deprecated by
    // the user-provided copy assignment below.
    value_range(const value_range<T>& range) = default;

    value_range<T>& operator=(const value_range<T>& range) noexcept { 
        min_ = range.min(); 
        max_ = range.max(); 
        return *this; 
    }

    bool operator==(const value_range<T>& range) const noexcept { return min() == range.min() && max() == range.max(); }
    bool operator!=(const value_range<T>& range) const noexcept { return !(*this == range); }

    bool operator<(const value_range<T>& range) const noexcept { return range_size() < range.range_size(); }
    bool operator>(const value_range<T>& range) const noexcept { return range_size() > range.range_size(); }

    bool operator<=(const value_range<T>& range) const noexcept { return range_size() <= range.range_size(); }
    bool operator>=(const value_range<T>& range) const noexcept { return range_size() >= range.range_size(); }

    // Integer arithmetic saturates: a corner whose result would leave the
    // representable range is clamped to the nearest bound, because a wrapped
    // value is silently wrong and long long has no wider type to widen into.
    // Saturation keeps the result an enclosure, so every true value stays
    // inside it, but the magnitude of an out-of-range result is lost:
    // value_range<int>(100000, 200000) squared reports [INT_MAX, INT_MAX]
    // while the true product is 1e10 .. 4e10. Use try_multiply / try_add /
    // try_subtract / try_divide when the caller has to know that a clamp or an
    // unbounded answer happened.
    value_range<T> operator+(const value_range<T>& range) const noexcept { 
        T lo = T(0);
        T hi = T(0);
        added(min(), range.min(), lo);
        added(max(), range.max(), hi);
        return value_range<T>(lo, hi);
    }
    value_range<T> operator-(const value_range<T>& range) const noexcept { 
        T lo = T(0);
        T hi = T(0);
        subtracted(min(), range.max(), lo);
        subtracted(max(), range.min(), hi);
        return value_range<T>(lo, hi);
    }
    value_range<T> operator*(const value_range<T>& range) const noexcept {
        value_range<T> result;
        mmupp::numeric::try_multiply(*this, range, result);
        return result;
    }
    value_range<T> operator/(const value_range<T>& range) const noexcept { 
        value_range<T> result;
        divide(range, result);
        return result;
    }

private:
    template <typename U>
    friend bool try_multiply(const value_range<U>&, const value_range<U>&, value_range<U>&) noexcept;
    template <typename U>
    friend bool try_add(const value_range<U>&, const value_range<U>&, value_range<U>&) noexcept;
    template <typename U>
    friend bool try_subtract(const value_range<U>&, const value_range<U>&, value_range<U>&) noexcept;
    template <typename U>
    friend bool try_divide(const value_range<U>&, const value_range<U>&, value_range<U>&) noexcept;

    // Implementation of operator/ and try_divide. Returns false when the result
    // must not be treated as an exact answer: the divisor range contains zero, so
    // the result is an enclosure of a set that is unbounded or empty, or a corner
    // clamped because of INT_MIN / -1.
    bool divide(const value_range<T>& range, value_range<T>& result) const noexcept {
        // Interval division is only defined for a divisor range that does not
        // contain zero: a zero bound would be evaluated as a corner and trap the
        // process (integer division by zero, or INT_MIN / -1 overflow).
        if (range.invalid()) {
            result = whole();
            return false;
        }

        if (range.min() <= T(0) && range.max() >= T(0)) {
            if constexpr (std::is_integral_v<T>) {
                // For a discrete type every element of the divisor range is a
                // representable integer, so the extremes of the quotient are
                // reached at the non-zero extrema of the divisor range: the
                // non-zero bounds, plus +/-1 whenever zero is contained.
                T denom[4];
                int n = 0;
                if (range.min() != T(0)) denom[n++] = range.min();
                if (range.max() != T(0)) denom[n++] = range.max();
                if constexpr (std::is_signed_v<T>) {
                    if (range.min() <= T(-1) && range.max() >= T(-1)) denom[n++] = T(-1);
                }
                if (range.min() <= T(1) && range.max() >= T(1)) denom[n++] = T(1);

                if (n == 0) {
                    result = whole();
                    return false;
                }

                T lo = T(0);
                T hi = T(0);
                divided(min(), denom[0], lo);
                hi = lo;
                for (int i = 0; i < n; ++i) {
                    T q1 = T(0);
                    T q2 = T(0);
                    divided(min(), denom[i], q1);
                    divided(max(), denom[i], q2);
                    lo = (std::min)(lo, (std::min)(q1, q2));
                    hi = (std::max)(hi, (std::max)(q1, q2));
                }
                result = value_range<T>(lo, hi);
                return false;
            } else {
                // For a continuous type a divisor approaching zero makes the
                // quotient unbounded: the missing bound is clamped to the widest
                // representable value. A divisor that contains zero strictly
                // splits the result into two rays, whose hull is the whole line.
                const T lo_limit = std::numeric_limits<T>::lowest();
                const T hi_limit = std::numeric_limits<T>::max();

                if (range.min() != T(0) && range.max() != T(0)) {
                    result = whole();
                } else if (range.min() == T(0)) {
                    if (max() < T(0))       result = value_range<T>(lo_limit, max() / range.max());
                    else if (min() < T(0))  result = value_range<T>(lo_limit, hi_limit);
                    else                    result = value_range<T>(min() / range.max(), hi_limit);
                } else {
                    if (max() < T(0))       result = value_range<T>(max() / range.min(), hi_limit);
                    else if (min() < T(0))  result = value_range<T>(lo_limit, hi_limit);
                    else                    result = value_range<T>(lo_limit, min() / range.min());
                }
                return false;
            }
        }

        if constexpr (std::is_integral_v<T>) {
            // The divisor has a fixed sign. It determines the numerator for
            // each extreme, then the numerator's sign selects the divisor.
            const T lower = range.min() > T(0) ? min() : max();
            const T upper = range.min() > T(0) ? max() : min();
            T lo, hi;
            bool exact = divided(lower, lower < T(0) ? range.min() : range.max(), lo);
            exact = divided(upper, upper < T(0) ? range.max() : range.min(), hi) && exact;
            result = value_range<T>(lo, hi);
            return exact;
        }

        T c0 = T(0);
        T c1 = T(0);
        T c2 = T(0);
        T c3 = T(0);
        bool exact = divided(min(), range.min(), c0);
        exact = divided(max(), range.min(), c1) && exact;
        exact = divided(min(), range.max(), c2) && exact;
        exact = divided(max(), range.max(), c3) && exact;
        result = value_range<T>((std::min)({c0, c1, c2, c3}),
                                (std::max)({c0, c1, c2, c3}));
        return exact;
    }

    // Widest representable range, used when the true result cannot be expressed.
    static value_range<T> whole() noexcept {
        if constexpr (std::is_floating_point_v<T>)
            return value_range<T>(std::numeric_limits<T>::lowest(), std::numeric_limits<T>::max());
        else
            return value_range<T>(std::numeric_limits<T>::min(), std::numeric_limits<T>::max());
    }

    // Division that saturates instead of trapping on INT_MIN / -1.
    // Returns false when the quotient had to be clamped; floats never clamp.
    static bool divided(T numerator, T denominator, T& out) noexcept {
        // The clamp only makes sense for signed integers: INT_MIN / -1 has no
        // representable quotient there. Floating point types are signed too,
        // but numeric_limits<float>::min() is an ordinary small positive value,
        // not the most negative one, so the guard must not run for them.
        if constexpr (std::is_signed_v<T> && std::is_integral_v<T>) {
            if (denominator == T(-1) && numerator == std::numeric_limits<T>::min()) {
                out = std::numeric_limits<T>::max();
                return false;
            }
        }
        out = static_cast<T>(numerator / denominator);
        return true;
    }

    // Multiplication that saturates instead of wrapping on integer overflow.
    // Returns false when a corner had to be clamped; float types never clamp.
    static bool multiplied(T a, T b, T& out) noexcept {
        if constexpr (!std::is_integral_v<T>) {
            out = static_cast<T>(a * b);
            return true;
        } else if constexpr (!std::is_signed_v<T>) {
            if (a != T(0) && b > std::numeric_limits<T>::max() / a) {
                out = std::numeric_limits<T>::max();
                return false;
            }
            out = static_cast<T>(a * b);
            return true;
        } else {
            out = T(0);
            if (a == T(0) || b == T(0))
                return true;

            // Magnitudes are computed in the unsigned counterpart, so the most
            // negative value cannot overflow while it is being negated.
            using U = std::make_unsigned_t<T>;
            const U sign_bit = sign_bit_of<U>();
            const bool negative = (a < T(0)) != (b < T(0));
            const U ua = a < T(0) ? static_cast<U>(U(0) - static_cast<U>(a)) : static_cast<U>(a);
            const U ub = b < T(0) ? static_cast<U>(U(0) - static_cast<U>(b)) : static_cast<U>(b);
            const U limit = negative ? sign_bit : static_cast<U>(sign_bit - 1);

            if (ua > limit / ub) {
                out = negative ? std::numeric_limits<T>::min() : std::numeric_limits<T>::max();
                return false;
            }

            const U magnitude = static_cast<U>(ua * ub);
            if (!negative)
                out = static_cast<T>(magnitude);
            else if (magnitude == sign_bit)
                out = std::numeric_limits<T>::min();
            else
                out = static_cast<T>(-static_cast<T>(magnitude));
            return true;
        }
    }

    // Highest bit of the unsigned counterpart of T.
    template <typename U>
    static constexpr U sign_bit_of() noexcept {
        return static_cast<U>(U(1) << (std::numeric_limits<U>::digits - 1));
    }

    // Rebuilds a signed value from its bit pattern without relying on an
    // implementation-defined unsigned-to-signed conversion. The parameter type is
    // deduced so that the unsigned counterpart is never formed for float types.
    template <typename U>
    static T from_bits(U bits) noexcept {
        if constexpr (!std::is_signed_v<T>) {
            return static_cast<T>(bits);
        } else {
            using V = std::make_unsigned_t<T>;
            const V sign_bit = sign_bit_of<V>();
            if ((bits & sign_bit) == 0)
                return static_cast<T>(bits);

            const V magnitude = static_cast<V>(static_cast<V>(~bits) + V(1));
            if (magnitude == sign_bit)
                return std::numeric_limits<T>::min();
            return static_cast<T>(-static_cast<T>(magnitude));
        }
    }

    // Addition that saturates instead of wrapping on integer overflow.
    // Returns false when a bound had to be clamped; float types never clamp.
    static bool added(T a, T b, T& out) noexcept {
        if constexpr (!std::is_integral_v<T>) {
            out = static_cast<T>(a + b);
            return true;
        } else if constexpr (!std::is_signed_v<T>) {
            if (a > static_cast<T>(std::numeric_limits<T>::max() - b)) {
                out = std::numeric_limits<T>::max();
                return false;
            }
            out = static_cast<T>(a + b);
            return true;
        } else {
            using U = std::make_unsigned_t<T>;
            const U sign_bit = sign_bit_of<U>();
            const U ua = static_cast<U>(a);
            const U ub = static_cast<U>(b);
            const U sum = static_cast<U>(ua + ub);

            // Same signs and a wrapped result means the true sum left the range.
            if (((ua ^ sum) & (ub ^ sum) & sign_bit) != 0) {
                out = (ua & sign_bit) ? std::numeric_limits<T>::min()
                                      : std::numeric_limits<T>::max();
                return false;
            }
            // On two's complement targets the check above proves a + b fits.
            // No need to reconstruct its sign and magnitude a second time.
            if constexpr (std::numeric_limits<T>::min() < -std::numeric_limits<T>::max())
                out = static_cast<T>(a + b);
            else
                out = from_bits(sum);
            return true;
        }
    }

    // Subtraction that saturates instead of wrapping on integer overflow.
    // Returns false when a bound had to be clamped; float types never clamp.
    static bool subtracted(T a, T b, T& out) noexcept {
        if constexpr (!std::is_integral_v<T>) {
            out = static_cast<T>(a - b);
            return true;
        } else if constexpr (!std::is_signed_v<T>) {
            if (a < b) {
                out = T(0);
                return false;
            }
            out = static_cast<T>(a - b);
            return true;
        } else {
            using U = std::make_unsigned_t<T>;
            const U sign_bit = sign_bit_of<U>();
            const U ua = static_cast<U>(a);
            const U ub = static_cast<U>(b);
            const U diff = static_cast<U>(ua - ub);

            // Opposite signs and a wrapped result means the true difference left
            // the range.
            if (((ua ^ ub) & (ua ^ diff) & sign_bit) != 0) {
                out = (ua & sign_bit) ? std::numeric_limits<T>::min()
                                      : std::numeric_limits<T>::max();
                return false;
            }
            out = from_bits(diff);
            return true;
        }
    }

    template<typename U = T>
    static constexpr auto range_diff(T _max, T _min) noexcept {
        if constexpr (std::is_integral_v<U>) {
            // Operands narrower than int are promoted to int by the subtraction,
            // so a difference that crosses zero could come out negative.
            // Casting the difference back to the unsigned counterpart restores
            // the modulo-2^N width the comparison operators need.
            using V = std::make_unsigned_t<U>;
            return static_cast<V>(static_cast<V>(_max) - static_cast<V>(_min));
        } else {
            return _max - _min;
        }
    }

    constexpr auto range_size() const noexcept { return range_diff(max_, min_); }

    T min_;
    T max_;
};

template <typename T>
bool try_multiply(const value_range<T>& a, const value_range<T>& b,
                  value_range<T>& result) noexcept {
    // Read both operands before writing result, which may alias either one.
    T c[4] = { T(0), T(0), T(0), T(0) };
    bool exact = value_range<T>::multiplied(a.min(), b.min(), c[0]);
    if constexpr (std::is_integral_v<T>) {
        // On nonnegative intervals the diagonal bounds every product, so
        // checking it also detects every possible saturation.
        if (a.min() >= T(0) && b.min() >= T(0)) {
            exact = value_range<T>::multiplied(a.max(), b.max(), c[3]) && exact;
            result = value_range<T>(c[0], c[3]);
            return exact;
        }
    }
    exact = value_range<T>::multiplied(a.max(), b.min(), c[1]) && exact;
    exact = value_range<T>::multiplied(a.min(), b.max(), c[2]) && exact;
    exact = value_range<T>::multiplied(a.max(), b.max(), c[3]) && exact;
    T lo = c[0];
    T hi = c[0];
    for (int i = 1; i < 4; ++i) {
        lo = (std::min)(lo, c[i]);
        hi = (std::max)(hi, c[i]);
    }
    result = value_range<T>(lo, hi);
    return exact;
}

template <typename T>
bool try_add(const value_range<T>& a, const value_range<T>& b,
             value_range<T>& result) noexcept {
    T lo = T(0);
    T hi = T(0);
    bool exact = value_range<T>::added(a.min(), b.min(), lo);
    exact = value_range<T>::added(a.max(), b.max(), hi) && exact;
    result = value_range<T>(lo, hi);
    return exact;
}

template <typename T>
bool try_subtract(const value_range<T>& a, const value_range<T>& b,
                  value_range<T>& result) noexcept {
    T lo = T(0);
    T hi = T(0);
    bool exact = value_range<T>::subtracted(a.min(), b.max(), lo);
    exact = value_range<T>::subtracted(a.max(), b.min(), hi) && exact;
    result = value_range<T>(lo, hi);
    return exact;
}

template <typename T>
bool try_divide(const value_range<T>& a, const value_range<T>& b,
                value_range<T>& result) noexcept {
    return a.divide(b, result);
}

}
}

#pragma pop_macro("max")
#pragma pop_macro("min")

#endif // !MMUPP_NUMERIC_VALUE_RANGE_H_INCLUDED
