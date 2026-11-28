
#ifndef MMUPP_NUMERIC_VALUE_RANGE_H_INCLUDED
#define MMUPP_NUMERIC_VALUE_RANGE_H_INCLUDED

#include <algorithm>
#include <limits>
#include <type_traits>
#include <utility>

#ifdef min
#define MIN_ORIGINAL min
#undef min
#endif

#ifdef max
#define MAX_ORIGINAL max
#undef max
#endif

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
    // try_subtract when the caller has to know that a clamp happened.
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
        T c[4] = { T(0), T(0), T(0), T(0) };
        multiplied(min(), range.min(), c[0]);
        multiplied(max(), range.min(), c[1]);
        multiplied(min(), range.max(), c[2]);
        multiplied(max(), range.max(), c[3]);
        return value_range<T>((std::min)({c[0], c[1], c[2], c[3]}),
                              (std::max)({c[0], c[1], c[2], c[3]}));
    }
    value_range<T> operator/(const value_range<T>& range) const noexcept { 
        // Interval division is only defined for a divisor range that does not
        // contain zero: a zero bound would be evaluated as a corner and trap the
        // process (integer division by zero, or INT_MIN / -1 overflow).
        if (range.invalid())
            return whole();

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

                if (n == 0) return whole();

                T lo = divided(min(), denom[0]);
                T hi = lo;
                for (int i = 0; i < n; ++i) {
                    T q1 = divided(min(), denom[i]);
                    T q2 = divided(max(), denom[i]);
                    lo = (std::min)(lo, (std::min)(q1, q2));
                    hi = (std::max)(hi, (std::max)(q1, q2));
                }
                return value_range<T>(lo, hi);
            } else {
                // For a continuous type a divisor approaching zero makes the
                // quotient unbounded: the missing bound is clamped to the widest
                // representable value. A divisor that contains zero strictly
                // splits the result into two rays, whose hull is the whole line.
                const T lo_limit = std::numeric_limits<T>::lowest();
                const T hi_limit = std::numeric_limits<T>::max();

                if (range.min() != T(0) && range.max() != T(0))
                    return whole();

                if (range.min() == T(0)) {
                    if (max() < T(0)) return value_range<T>(lo_limit, max() / range.max());
                    if (min() < T(0)) return value_range<T>(lo_limit, hi_limit);
                    return value_range<T>(min() / range.max(), hi_limit);
                }

                if (max() < T(0)) return value_range<T>(max() / range.min(), hi_limit);
                if (min() < T(0)) return value_range<T>(lo_limit, hi_limit);
                return value_range<T>(lo_limit, min() / range.min());
            }
        }

        auto minv = (std::min)({divided(min(), range.min()), divided(max(), range.min()), divided(min(), range.max()), divided(max(), range.max())});
        auto maxv = (std::max)({divided(min(), range.min()), divided(max(), range.min()), divided(min(), range.max()), divided(max(), range.max())});

        return value_range<T>(minv, maxv);
    }

private:
    template <typename U>
    friend bool try_multiply(const value_range<U>&, const value_range<U>&, value_range<U>&) noexcept;
    template <typename U>
    friend bool try_add(const value_range<U>&, const value_range<U>&, value_range<U>&) noexcept;
    template <typename U>
    friend bool try_subtract(const value_range<U>&, const value_range<U>&, value_range<U>&) noexcept;

    // Widest representable range, used when the true result cannot be expressed.
    static value_range<T> whole() noexcept {
        if constexpr (std::is_floating_point_v<T>)
            return value_range<T>(std::numeric_limits<T>::lowest(), std::numeric_limits<T>::max());
        else
            return value_range<T>(std::numeric_limits<T>::min(), std::numeric_limits<T>::max());
    }

    // Integer division that saturates instead of trapping on INT_MIN / -1.
    static T divided(T numerator, T denominator) noexcept {
        if constexpr (std::is_signed_v<T>) {
            if (denominator == T(-1) && numerator == std::numeric_limits<T>::min())
                return std::numeric_limits<T>::max();
        }
        return numerator / denominator;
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
            return std::make_unsigned_t<U>(_max) - std::make_unsigned_t<U>(_min);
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
    // Every corner is computed before result is assigned, so result may alias a
    // or b.
    T c[4] = { T(0), T(0), T(0), T(0) };
    bool exact = value_range<T>::multiplied(a.min(), b.min(), c[0]);
    exact = value_range<T>::multiplied(a.max(), b.min(), c[1]) && exact;
    exact = value_range<T>::multiplied(a.min(), b.max(), c[2]) && exact;
    exact = value_range<T>::multiplied(a.max(), b.max(), c[3]) && exact;
    result = value_range<T>((std::min)({c[0], c[1], c[2], c[3]}),
                            (std::max)({c[0], c[1], c[2], c[3]}));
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

}
}

#ifdef MAX_ORIGINAL
#define max MAX_ORIGINAL
#undef MAX_ORIGINAL
#endif

#ifdef MIN_ORIGINAL
#define min MIN_ORIGINAL
#undef MIN_ORIGINAL
#endif

#endif // !MMUPP_NUMERIC_VALUE_RANGE_H_INCLUDED
