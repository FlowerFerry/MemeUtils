#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_tostring.hpp>
#include <catch2/catch_approx.hpp>
#include <mmutilspp/numeric/value_range.h>
#include <cstdint>
#include <limits>

using mmupp::numeric::value_range;

TEST_CASE("value_range default construction is invalid", "[value_range]") {
    value_range<int> r;
    CHECK(r.min() == 0);
    CHECK(r.max() == 0);
    CHECK(r.invalid());
}

TEST_CASE("value_range normal construction", "[value_range]") {
    value_range<int> r(1, 10);
    CHECK(r.min() == 1);
    CHECK(r.max() == 10);
    CHECK_FALSE(r.invalid());
}

TEST_CASE("value_range inverted construction auto-swaps min and max", "[value_range]") {
    value_range<int> r(10, 1);
    CHECK(r.min() == 1);
    CHECK(r.max() == 10);
    CHECK_FALSE(r.invalid());
}

TEST_CASE("value_range contains: inclusive boundaries and middle values", "[value_range]") {
    value_range<int> r(1, 10);
    CHECK(r.contains(1));
    CHECK(r.contains(5));
    CHECK(r.contains(10));
    CHECK_FALSE(r.contains(0));
    CHECK_FALSE(r.contains(11));
}

TEST_CASE("value_range contains on invalid range always returns true", "[value_range]") {
    value_range<int> r;
    CHECK(r.contains(0));
    CHECK(r.contains(42));
    CHECK(r.contains(-100));
}

TEST_CASE("value_range contains_exclusive excludes boundaries, includes middle", "[value_range]") {
    value_range<int> r(1, 10);
    CHECK_FALSE(r.contains_exclusive(1));
    CHECK(r.contains_exclusive(5));
    CHECK_FALSE(r.contains_exclusive(10));
    CHECK_FALSE(r.contains_exclusive(0));
    CHECK_FALSE(r.contains_exclusive(11));
}

TEST_CASE("value_range contains_exclusive on invalid range always returns true", "[value_range]") {
    value_range<int> r;
    CHECK(r.contains_exclusive(0));
    CHECK(r.contains_exclusive(99));
}

TEST_CASE("value_range set updates both bounds", "[value_range]") {
    value_range<int> r(1, 10);
    r.set(20, 30);
    CHECK(r.min() == 20);
    CHECK(r.max() == 30);
}

TEST_CASE("value_range set with inverted args auto-swaps", "[value_range]") {
    value_range<int> r;
    r.set(50, 10);
    CHECK(r.min() == 10);
    CHECK(r.max() == 50);
}

TEST_CASE("value_range reset makes range invalid", "[value_range]") {
    value_range<int> r(1, 10);
    r.reset();
    CHECK(r.min() == 0);
    CHECK(r.max() == 0);
    CHECK(r.invalid());
}

TEST_CASE("value_range set_min updates lower bound", "[value_range]") {
    value_range<int> r(5, 15);
    r.set_min(2);
    CHECK(r.min() == 2);
    CHECK(r.max() == 15);
}

TEST_CASE("value_range set_max updates upper bound", "[value_range]") {
    value_range<int> r(5, 15);
    r.set_max(25);
    CHECK(r.min() == 5);
    CHECK(r.max() == 25);
}

TEST_CASE("value_range set_min swaps if new min exceeds current max", "[value_range]") {
    value_range<int> r(5, 15);
    r.set_min(20);
    CHECK(r.min() == 15);
    CHECK(r.max() == 20);
}

TEST_CASE("value_range set_max swaps if new max is below current min", "[value_range]") {
    value_range<int> r(10, 20);
    r.set_max(5);
    CHECK(r.min() == 5);
    CHECK(r.max() == 10);
}

TEST_CASE("value_range equality: equal ranges compare equal", "[value_range]") {
    value_range<int> a(1, 10);
    value_range<int> b(1, 10);
    CHECK(a == b);
    CHECK_FALSE(a != b);
}

TEST_CASE("value_range equality: different ranges compare not-equal", "[value_range]") {
    value_range<int> a(1, 10);
    value_range<int> b(2, 10);
    CHECK_FALSE(a == b);
    CHECK(a != b);
}

TEST_CASE("value_range comparison operators compare by range size", "[value_range]") {
    value_range<int> small_(1, 5);  // size 4
    value_range<int> large_(1, 10); // size 9
    CHECK(small_ < large_);
    CHECK(large_ > small_);
    CHECK(small_ <= large_);
    CHECK(large_ >= small_);
    CHECK(small_ <= small_);
    CHECK(small_ >= small_);
    CHECK_FALSE(small_ > large_);
    CHECK_FALSE(large_ < small_);
}

TEST_CASE("value_range operator+ adds corresponding bounds", "[value_range]") {
    value_range<int> a(1, 5);
    value_range<int> b(2, 3);
    auto c = a + b;
    CHECK(c.min() == 3);
    CHECK(c.max() == 8);
}

TEST_CASE("value_range operator- uses interval subtraction", "[value_range]") {
    value_range<int> a(10, 20);
    value_range<int> b(1, 5);
    auto c = a - b;
    // interval subtraction: [a.min - b.max, a.max - b.min] = [5, 19]
    CHECK(c.min() == 5);
    CHECK(c.max() == 19);
}

TEST_CASE("value_range operator* chooses correct product min/max", "[value_range]") {
    value_range<int> a(2, 4);
    value_range<int> b(3, 5);
    auto c = a * b;
    CHECK(c.min() == 6);
    CHECK(c.max() == 20);
}

TEST_CASE("value_range operator/ with valid divisor range", "[value_range]") {
    value_range<int> a(10, 20);
    value_range<int> b(2, 4);
    auto c = a / b;
    // min: min(10/2, 20/2, 10/4, 20/4) = min(5,10,2,5) = 2
    // max: max(5,10,2,5) = 10
    CHECK(c.min() == 2);
    CHECK(c.max() == 10);
}

TEST_CASE("value_range operator/ by invalid range returns full extent", "[value_range]") {
    value_range<int> a(1, 10);
    value_range<int> zero;  // invalid (0,0)
    auto c = a / zero;
    CHECK(c.min() == std::numeric_limits<int>::min());
    CHECK(c.max() == std::numeric_limits<int>::max());
}

TEST_CASE("value_range works with double type", "[value_range]") {
    value_range<double> r(1.5, 3.5);
    CHECK(r.min() == 1.5);
    CHECK(r.max() == 3.5);
    CHECK(r.contains(2.0));
    CHECK_FALSE(r.contains(4.0));
}

TEST_CASE("value_range cross-type set copies bounds from other range type", "[value_range]") {
    value_range<int> r;
    value_range<double> src(1.7, 9.2);
    r.set(src);
    CHECK(r.min() == 1);
    CHECK(r.max() == 9);
}

TEST_CASE("value_range cross-type set swaps if source bounds are inverted", "[value_range]") {
    // source itself is normalized, so target receives ordered bounds
    value_range<int> r(50, 60);
    value_range<double> src(9.0, 2.0);  // constructor swaps -> (2,9)
    r.set(src);
    CHECK(r.min() == 2);
    CHECK(r.max() == 9);
}

TEST_CASE("value_range copy assignment copies bounds", "[value_range]") {
    value_range<int> a(3, 7);
    value_range<int> b;
    b = a;
    CHECK(b.min() == 3);
    CHECK(b.max() == 7);
    CHECK_FALSE(b.invalid());
}

TEST_CASE("value_range set_min on invalid range fills max with numeric_limits::max", "[value_range]") {
    value_range<int> r;
    r.set_min(5);
    CHECK(r.min() == 5);
    CHECK(r.max() == std::numeric_limits<int>::max());
    CHECK_FALSE(r.invalid());
}

TEST_CASE("value_range set_max on invalid int range fills min with numeric_limits::min", "[value_range]") {
    value_range<int> r;
    r.set_max(5);
    CHECK(r.min() == std::numeric_limits<int>::min());
    CHECK(r.max() == 5);
    CHECK_FALSE(r.invalid());
}

TEST_CASE("value_range set_max on invalid double range fills min with lowest", "[value_range]") {
    value_range<double> r;
    r.set_max(5.0);
    CHECK(r.min() == std::numeric_limits<double>::lowest());
    CHECK(r.max() == 5.0);
}

TEST_CASE("value_range set_min on invalid range then swap when min above filled max", "[value_range]") {
    // after filling max=INT_MAX, setting a huge min keeps order
    value_range<int> r;
    r.set_min(std::numeric_limits<int>::max());
    CHECK(r.min() == std::numeric_limits<int>::max());
}

TEST_CASE("value_range operator* across zero picks correct corners", "[value_range]") {
    value_range<int> a(-2, 3);
    value_range<int> b(-4, 5);
    auto c = a * b;
    // corners: (-2)(-4)=8, (3)(-4)=-12, (-2)(5)=-10, (3)(5)=15
    CHECK(c.min() == -12);
    CHECK(c.max() == 15);
}

TEST_CASE("value_range operator* with one negative range", "[value_range]") {
    value_range<int> a(2, 4);
    value_range<int> b(-3, -1);
    auto c = a * b;
    // corners: -2, -6, -12, -4
    CHECK(c.min() == -12);
    CHECK(c.max() == -2);
}

TEST_CASE("value_range operator* saturates when the full extent is scaled", "[value_range]") {
    value_range<int> a(std::numeric_limits<int>::min(), std::numeric_limits<int>::max());
    value_range<int> b(2, 2);
    auto c = a * b;
    // Every corner overflows; wrapping would report [-2, 0].
    CHECK(c.min() == std::numeric_limits<int>::min());
    CHECK(c.max() == std::numeric_limits<int>::max());
}

TEST_CASE("value_range operator* saturates both bounds when the product is huge", "[value_range]") {
    value_range<int> a(100000, 200000);
    value_range<int> b(100000, 200000);
    auto c = a * b;
    // 1e5*1e5 = 1e10 leaves the representable range entirely.
    CHECK(c.min() == std::numeric_limits<int>::max());
    CHECK(c.max() == std::numeric_limits<int>::max());
}

TEST_CASE("value_range operator* saturates only the corner that overflows", "[value_range]") {
    value_range<int> a(1, 2);
    value_range<int> b(1073741824, 1073741824);   // 2^30
    auto c = a * b;
    CHECK(c.min() == 1073741824);                 // 1 * 2^30 fits
    CHECK(c.max() == std::numeric_limits<int>::max());   // 2 * 2^30 does not
}

TEST_CASE("value_range operator* keeps values that only just fit", "[value_range]") {
    value_range<int> a(-46340, 46340);
    value_range<int> b(46340, 46341);
    auto c = a * b;
    // 46341^2 = 2147488281 would overflow, but every corner product here fits:
    // 46340*46341 = 2147441940 and -(46340*46341) = -2147441940.
    CHECK(c.min() == -2147441940);
    CHECK(c.max() == 2147441940);
}

TEST_CASE("value_range operator* by -1 saturates the positive side", "[value_range]") {
    value_range<int> a(std::numeric_limits<int>::min(), std::numeric_limits<int>::max());
    value_range<int> b(-1, -1);
    auto c = a * b;
    // INT_MIN * -1 = 2^31 is not representable.
    CHECK(c.min() == -std::numeric_limits<int>::max());
    CHECK(c.max() == std::numeric_limits<int>::max());
}

TEST_CASE("value_range operator* keeps INT_MIN * 1 exact", "[value_range]") {
    value_range<int> a(std::numeric_limits<int>::min(), std::numeric_limits<int>::min());
    value_range<int> b(1, 1);
    auto c = a * b;
    CHECK(c.min() == std::numeric_limits<int>::min());
    CHECK(c.max() == std::numeric_limits<int>::min());
}

TEST_CASE("value_range unsigned operator* saturates at the top", "[value_range]") {
    value_range<unsigned> a(65536u, 65536u);
    value_range<unsigned> b(65536u, 65536u);
    auto c = a * b;
    // 65536^2 = 2^32 does not fit in a 32-bit unsigned type.
    CHECK(c.min() == std::numeric_limits<unsigned>::max());
    CHECK(c.max() == std::numeric_limits<unsigned>::max());
}

TEST_CASE("value_range long long operator* saturates at the 64-bit boundary", "[value_range]") {
    const long long lmax = std::numeric_limits<long long>::max();
    const long long lmin = std::numeric_limits<long long>::min();

    // floor(sqrt(2^63)) = 3037000499: the largest square that still fits.
    auto fits = value_range<long long>(3037000499LL, 3037000499LL)
              * value_range<long long>(3037000499LL, 3037000499LL);
    CHECK(fits.min() == 9223372030926249001LL);

    auto over = value_range<long long>(3037000500LL, 3037000500LL)
              * value_range<long long>(3037000500LL, 3037000500LL);
    CHECK(over.min() == lmax);

    auto negated = value_range<long long>(lmin, lmin) * value_range<long long>(-1LL, -1LL);
    CHECK(negated.min() == lmax);

    auto identity = value_range<long long>(lmin, lmin) * value_range<long long>(1LL, 1LL);
    CHECK(identity.min() == lmin);
}

TEST_CASE("value_range long long operator+ and operator- saturate", "[value_range]") {
    const long long lmax = std::numeric_limits<long long>::max();
    const long long lmin = std::numeric_limits<long long>::min();

    auto up = value_range<long long>(lmax - 1, lmax) + value_range<long long>(1LL, 2LL);
    CHECK(up.min() == lmax);
    CHECK(up.max() == lmax);

    auto down = value_range<long long>(lmin, lmin + 1) - value_range<long long>(1LL, 2LL);
    CHECK(down.min() == lmin);
    CHECK(down.max() == lmin);
}

TEST_CASE("value_range unsigned long long operator* saturates", "[value_range]") {
    const unsigned long long umax = std::numeric_limits<unsigned long long>::max();
    auto r = value_range<unsigned long long>(1ull << 32, 1ull << 32)
           * value_range<unsigned long long>(1ull << 32, 1ull << 32);
    CHECK(r.min() == umax);
    CHECK(r.max() == umax);
}

TEST_CASE("value_range try_multiply reports whether the result is exact", "[value_range]") {
    value_range<int> r;

    value_range<int> a(2, 4);
    value_range<int> b(3, 5);
    CHECK(try_multiply(a, b, r));
    CHECK(r.min() == 6);
    CHECK(r.max() == 20);

    value_range<int> big(100000, 200000);
    CHECK_FALSE(try_multiply(big, big, r));
    CHECK(r.min() == std::numeric_limits<int>::max());
    CHECK(r.max() == std::numeric_limits<int>::max());

    // One clamped corner is enough to report a non-exact result.
    value_range<int> one(1, 2);
    value_range<int> half(1073741824, 1073741824);
    CHECK_FALSE(try_multiply(one, half, r));
    CHECK(r.min() == 1073741824);
    CHECK(r.max() == std::numeric_limits<int>::max());
}

TEST_CASE("value_range try_add and try_subtract report whether the result is exact", "[value_range]") {
    value_range<int> r;
    const int imax = std::numeric_limits<int>::max();
    const int imin = std::numeric_limits<int>::min();

    CHECK(try_add(value_range<int>(1, 5), value_range<int>(2, 3), r));
    CHECK(r.min() == 3);
    CHECK(r.max() == 8);

    CHECK(try_subtract(value_range<int>(1, 5), value_range<int>(1, 5), r));
    CHECK(r.min() == -4);
    CHECK(r.max() == 4);

    value_range<int> top(imax - 5, imax);
    CHECK_FALSE(try_add(top, value_range<int>(1, 2), r));
    CHECK(r.max() == imax);

    value_range<int> bottom(imin, imin + 5);
    CHECK_FALSE(try_subtract(bottom, value_range<int>(1, 2), r));
    CHECK(r.min() == imin);
}

TEST_CASE("signed range addition preserves exact extrema with aliased output", "[value_range]") {
    using R = value_range<std::int64_t>;
    const auto low = (std::numeric_limits<std::int64_t>::min)();
    const auto high = (std::numeric_limits<std::int64_t>::max)();
    R bounds(low + 1, high - 1);
    CHECK(try_add(bounds, R(-1, 1), bounds));
    CHECK(bounds == R(low, high));
    CHECK_FALSE(try_add(bounds, bounds, bounds));
    CHECK(bounds == R(low, high));
    CHECK(R(low, low) + R(high, high) == R(-1, -1));
}

TEST_CASE("value_range try_multiply tolerates an aliased result", "[value_range]") {
    value_range<int> a(2, 4);
    value_range<int> b(3, 5);
    CHECK(try_multiply(a, b, a));
    CHECK(a.min() == 6);
    CHECK(a.max() == 20);
}

TEST_CASE("integer product bounds preserve saturation and aliased operands", "[value_range]") {
    using R = value_range<std::int64_t>;
    constexpr auto top = (std::numeric_limits<std::int64_t>::max)();
    R a(0, top / 2 + 1);
    R b(1, 2);
    CHECK(a * b == R(0, top));
    CHECK_FALSE(try_multiply(a, b, b));
    CHECK(b == R(0, top));

    R square(3037000499LL, 3037000500LL);
    CHECK_FALSE(try_multiply(square, square, square));
    CHECK(square == R(9223372030926249001LL, top));

    using U = value_range<std::uint16_t>;
    U x(255, 257);
    CHECK(try_multiply(x, U(0, 255), x));
    CHECK(x == U(0, 65535));
}

TEST_CASE("integer division selects both extrema before overwriting either input", "[value_range]") {
    using R = value_range<int>;
    const auto bottom = (std::numeric_limits<int>::min)();
    const auto top = (std::numeric_limits<int>::max)();
    R a(-17, 11);
    R b(-5, -2);
    CHECK(try_divide(a, b, b));
    CHECK(b == R(-5, 8));
    CHECK(try_divide(a, R(2, 5), a));
    CHECK(a == R(-8, 5));

    R negative(-9, -2);
    CHECK(try_divide(negative, negative, negative));
    CHECK(negative == R(0, 4));
    R limit(bottom, -7);
    CHECK_FALSE(try_divide(limit, R(-4, -1), limit));
    CHECK(limit == R(1, top));
    CHECK(R(3, 18) / R(-9, -2) == R(-9, 0));
    CHECK(R(-18, -3) / R(2, 9) == R(-9, 0));
}

TEST_CASE("value_range try_multiply on double never reports a clamp", "[value_range]") {
    value_range<double> r;
    value_range<double> huge(1e300, 1e300);
    CHECK(try_multiply(huge, huge, r));          // overflows to inf, which is not a clamp
    CHECK(r.min() == std::numeric_limits<double>::infinity());
}

TEST_CASE("value_range try_divide reports an unusable answer", "[value_range]") {
    value_range<int> r;

    // Divisor free of zero, no INT_MIN / -1: exact.
    CHECK(try_divide(value_range<int>(10, 20), value_range<int>(2, 4), r));
    CHECK(r.min() == 2);
    CHECK(r.max() == 10);

    // A divisor that contains zero makes the answer an enclosure, not a value.
    CHECK_FALSE(try_divide(value_range<int>(10, 20), value_range<int>(0, 2), r));
    CHECK(r.min() == 5);
    CHECK(r.max() == 20);

    CHECK_FALSE(try_divide(value_range<int>(10, 20), value_range<int>(-2, 0), r));
    CHECK(r.min() == -20);
    CHECK(r.max() == -5);

    CHECK_FALSE(try_divide(value_range<int>(10, 20), value_range<int>(-2, 2), r));
    CHECK(r.min() == -20);
    CHECK(r.max() == 20);

    CHECK_FALSE(try_divide(value_range<int>(10, 20), value_range<int>(), r));
    CHECK(r.min() == std::numeric_limits<int>::min());
    CHECK(r.max() == std::numeric_limits<int>::max());
}

TEST_CASE("value_range try_divide reports a clamped INT_MIN / -1", "[value_range]") {
    const int imin = std::numeric_limits<int>::min();

    // The divisor here holds no zero, so only the clamp can make it inexact.
    value_range<int> r;
    CHECK_FALSE(try_divide(value_range<int>(imin, imin), value_range<int>(-1, -1), r));
    CHECK(r.min() == std::numeric_limits<int>::max());

    auto op = value_range<int>(imin, imin) / value_range<int>(-1, -1);
    CHECK(op.min() == r.min());
}

TEST_CASE("value_range double try_divide reports a zero-containing divisor", "[value_range]") {
    value_range<double> r;
    value_range<double> a(10.0, 20.0);

    CHECK(try_divide(a, value_range<double>(2.0, 4.0), r));
    CHECK(r.min() == Catch::Approx(2.5));
    CHECK(r.max() == Catch::Approx(10.0));

    CHECK_FALSE(try_divide(a, value_range<double>(0.0, 2.0), r));
    CHECK(r.min() == Catch::Approx(5.0));
    CHECK(r.max() == std::numeric_limits<double>::max());

    CHECK_FALSE(try_divide(a, value_range<double>(-2.0, 2.0), r));
    CHECK(r.min() == std::numeric_limits<double>::lowest());
    CHECK(r.max() == std::numeric_limits<double>::max());
}

TEST_CASE("value_range operator/ across zero covers the whole numerator", "[value_range]") {
    value_range<int> a(-10, 10);
    value_range<int> b(-2, 2);
    auto c = a / b;
    // The divisor range contains +/-1, so 10/1 = 10 belongs to the result.
    // Evaluating only the +/-2 corners would drop it and report [-5, 5].
    CHECK(c.min() == -10);
    CHECK(c.max() == 10);
}

TEST_CASE("value_range operator/ with a zero lower divisor bound", "[value_range]") {
    value_range<int> a(10, 20);
    value_range<int> b(0, 2);   // 10/0 used to trap the process here
    auto c = a / b;
    // Divisor set is {1, 2}: 10/1=10, 20/1=20, 10/2=5, 20/2=10
    CHECK(c.min() == 5);
    CHECK(c.max() == 20);
}

TEST_CASE("value_range operator/ with an inverted zero divisor bound auto-swaps", "[value_range]") {
    value_range<int> a(10, 20);
    value_range<int> b(2, 0);   // the constructor normalises this to [0, 2]
    CHECK(b.min() == 0);
    CHECK(b.max() == 2);
    auto c = a / b;
    CHECK(c.min() == 5);
    CHECK(c.max() == 20);
}

TEST_CASE("value_range operator/ with a zero upper divisor bound", "[value_range]") {
    value_range<int> a(10, 20);
    value_range<int> b(-2, 0);  // 10/0 used to trap the process here
    auto c = a / b;
    // Divisor set is {-2, -1}: 10/-2=-5, 20/-2=-10, 10/-1=-10, 20/-1=-20
    CHECK(c.min() == -20);
    CHECK(c.max() == -5);
}

TEST_CASE("value_range operator/ by [0, INT_MAX] stays finite", "[value_range]") {
    value_range<int> d;
    d.set_min(0);               // [0, INT_MAX]
    value_range<int> a(10, 20);
    auto c = a / d;
    // Divisor set is {1, INT_MAX}: 10/1=10, 20/1=20, x/INT_MAX=0
    CHECK(c.min() == 0);
    CHECK(c.max() == 20);
}

TEST_CASE("value_range operator/ by [-1, -1] saturates instead of overflowing", "[value_range]") {
    value_range<int> a(std::numeric_limits<int>::min(), std::numeric_limits<int>::max());
    value_range<int> b(-1, -1);
    auto c = a / b;
    // INT_MIN / -1 does not fit in int and traps like a division by zero.
    CHECK(c.min() == -std::numeric_limits<int>::max());
    CHECK(c.max() == std::numeric_limits<int>::max());
}

TEST_CASE("value_range operator/ chained after an invalid divisor stays safe", "[value_range]") {
    value_range<int> a(10, 20);
    value_range<int> zero;
    value_range<int> minus_one(-1, -1);
    auto c = (a / zero) / minus_one;   // (a) yields the full extent, then /-1
    CHECK(c.min() == -std::numeric_limits<int>::max());
    CHECK(c.max() == std::numeric_limits<int>::max());
}

TEST_CASE("value_range double operator/ by [0.0, 2.0] is unbounded above", "[value_range]") {
    value_range<double> a(10.0, 20.0);
    value_range<double> b(0.0, 2.0);
    auto c = a / b;
    // Divisor (0, 2]: the quotient grows without bound as the divisor shrinks.
    CHECK(c.min() == Catch::Approx(5.0));
    CHECK(c.max() == std::numeric_limits<double>::max());
}

TEST_CASE("value_range double operator/ by [0.0, 2.0] with a negative numerator", "[value_range]") {
    value_range<double> a(-20.0, -10.0);
    value_range<double> b(0.0, 2.0);
    auto c = a / b;
    CHECK(c.min() == std::numeric_limits<double>::lowest());
    CHECK(c.max() == Catch::Approx(-5.0));
}

TEST_CASE("value_range double operator/ by [-2.0, 0.0] is unbounded below", "[value_range]") {
    value_range<double> a(10.0, 20.0);
    value_range<double> b(-2.0, 0.0);
    auto c = a / b;
    CHECK(c.min() == std::numeric_limits<double>::lowest());
    CHECK(c.max() == Catch::Approx(-5.0));
}

TEST_CASE("value_range double operator/ by [-2.0, 0.0] with a negative numerator", "[value_range]") {
    value_range<double> a(-20.0, -10.0);
    value_range<double> b(-2.0, 0.0);
    auto c = a / b;
    CHECK(c.min() == Catch::Approx(5.0));
    CHECK(c.max() == std::numeric_limits<double>::max());
}

TEST_CASE("value_range double operator/ by [0.0, 2.0] with a sign change covers the whole line", "[value_range]") {
    value_range<double> a(-10.0, 10.0);
    value_range<double> b(0.0, 2.0);
    auto c = a / b;
    CHECK(c.min() == std::numeric_limits<double>::lowest());
    CHECK(c.max() == std::numeric_limits<double>::max());
}

TEST_CASE("value_range double operator/ by [-2.0, 2.0] covers the whole line", "[value_range]") {
    value_range<double> a(10.0, 20.0);
    value_range<double> b(-2.0, 2.0);
    auto c = a / b;
    // Zero strictly inside the divisor splits the result into two rays.
    CHECK(c.min() == std::numeric_limits<double>::lowest());
    CHECK(c.max() == std::numeric_limits<double>::max());
}

TEST_CASE("value_range double operator/ by an invalid range starts at lowest", "[value_range]") {
    value_range<double> a(10.0, 20.0);
    value_range<double> b;
    auto c = a / b;
    // numeric_limits<double>::min() is the smallest positive value, not lowest().
    CHECK(c.min() == std::numeric_limits<double>::lowest());
    CHECK(c.max() == std::numeric_limits<double>::max());
}

TEST_CASE("value_range operator+ with negative ranges", "[value_range]") {
    value_range<int> a(-5, -1);
    value_range<int> b(-3, 2);
    auto c = a + b;
    CHECK(c.min() == -8);
    CHECK(c.max() == 1);
}

TEST_CASE("value_range operator+ saturates at the top", "[value_range]") {
    value_range<int> a(std::numeric_limits<int>::max() - 5, std::numeric_limits<int>::max());
    value_range<int> b(1, 2);
    auto c = a + b;
    // Wrapping used to report max = -2147483643.
    CHECK(c.min() == std::numeric_limits<int>::max() - 4);
    CHECK(c.max() == std::numeric_limits<int>::max());
}

TEST_CASE("value_range operator+ saturates at the bottom", "[value_range]") {
    value_range<int> a(std::numeric_limits<int>::min(), std::numeric_limits<int>::min() + 5);
    value_range<int> b(-2, -1);
    auto c = a + b;
    CHECK(c.min() == std::numeric_limits<int>::min());
    CHECK(c.max() == std::numeric_limits<int>::min() + 4);
}

TEST_CASE("value_range operator+ keeps exact bounds at the limits", "[value_range]") {
    value_range<int> a(std::numeric_limits<int>::max() - 1, std::numeric_limits<int>::max() - 1);
    value_range<int> b(1, 1);
    auto c = a + b;
    CHECK(c.min() == std::numeric_limits<int>::max());
    CHECK(c.max() == std::numeric_limits<int>::max());

    value_range<int> d(std::numeric_limits<int>::min() + 1, std::numeric_limits<int>::min() + 1);
    value_range<int> e(-1, -1);
    auto f = d + e;
    CHECK(f.min() == std::numeric_limits<int>::min());
    CHECK(f.max() == std::numeric_limits<int>::min());
}

TEST_CASE("value_range operator- saturates at the bottom", "[value_range]") {
    value_range<int> a(std::numeric_limits<int>::min(), std::numeric_limits<int>::min() + 5);
    value_range<int> b(1, 2);
    auto c = a - b;
    // Wrapping used to report min = -2147483644.
    CHECK(c.min() == std::numeric_limits<int>::min());
    CHECK(c.max() == std::numeric_limits<int>::min() + 4);
}

TEST_CASE("value_range operator- saturates at the top", "[value_range]") {
    value_range<int> a(std::numeric_limits<int>::max() - 5, std::numeric_limits<int>::max());
    value_range<int> b(-2, -1);
    auto c = a - b;
    CHECK(c.min() == std::numeric_limits<int>::max() - 4);
    CHECK(c.max() == std::numeric_limits<int>::max());
}

TEST_CASE("value_range unsigned operator+ and operator- saturate", "[value_range]") {
    value_range<unsigned> a(std::numeric_limits<unsigned>::max() - 1, std::numeric_limits<unsigned>::max());
    value_range<unsigned> b(1u, 1u);
    auto sum = a + b;
    CHECK(sum.min() == std::numeric_limits<unsigned>::max());
    CHECK(sum.max() == std::numeric_limits<unsigned>::max());

    value_range<unsigned> d(0u, 1u);
    value_range<unsigned> e(1u, 1u);
    auto diff = d - e;
    CHECK(diff.min() == 0u);
    CHECK(diff.max() == 0u);
}

TEST_CASE("value_range operator- with negative ranges", "[value_range]") {
    value_range<int> a(-5, -1);
    value_range<int> b(-3, 2);
    auto c = a - b;
    CHECK(c.min() == -7);
    CHECK(c.max() == 2);
}

TEST_CASE("value_range double division yields fractional bounds", "[value_range]") {
    value_range<double> a(1.0, 2.0);
    value_range<double> b(2.0, 4.0);
    auto c = a / b;
    CHECK(c.min() == Catch::Approx(0.25));
    CHECK(c.max() == Catch::Approx(1.0));
}

TEST_CASE("value_range range_size uses unsigned diff for int extremes", "[value_range]") {
    value_range<int> wide(std::numeric_limits<int>::min(), std::numeric_limits<int>::max());
    value_range<int> small_(0, 1);
    CHECK(small_ < wide);
}

TEST_CASE("value_range try_divide by -1 keeps floating point min exact", "[value_range]") {
    // std::numeric_limits<T>::min() is the smallest positive normal for the
    // floating point types, so dividing it by -1 must stay exact. The integer
    // INT_MIN / -1 saturation guard must not be applied to float, double or
    // long double.
    {
        const float mn = std::numeric_limits<float>::min();
        value_range<float> r;
        CHECK(try_divide(value_range<float>(mn, mn), value_range<float>(-1.0f, -1.0f), r));
        CHECK(r.min() == -mn);
        CHECK(r.max() == -mn);
    }
    {
        const double mn = std::numeric_limits<double>::min();
        value_range<double> r;
        CHECK(try_divide(value_range<double>(mn, mn), value_range<double>(-1.0, -1.0), r));
        CHECK(r.min() == -mn);
        CHECK(r.max() == -mn);
    }
    {
        const long double mn = std::numeric_limits<long double>::min();
        value_range<long double> r;
        CHECK(try_divide(value_range<long double>(mn, mn), value_range<long double>(-1.0L, -1.0L), r));
        CHECK(r.min() == -mn);
        CHECK(r.max() == -mn);
    }
}

TEST_CASE("value_range try_divide on a floating range touching min() stays exact", "[value_range]") {
    // A range whose lower bound is numeric_limits<T>::min() used to hit the
    // INT_MIN / -1 clamp on that corner and report the whole positive extent.
    const double mn = std::numeric_limits<double>::min();
    value_range<double> r;
    CHECK(try_divide(value_range<double>(mn, 1.0), value_range<double>(-1.0, -1.0), r));
    CHECK(r.min() == -1.0);
    CHECK(r.max() == -mn);
}

TEST_CASE("value_range comparison on small signed types uses the true range width", "[value_range]") {
    // range_diff() computes the unsigned difference in a type narrower than int,
    // so the operands are promoted to int; a range that straddles zero used to
    // yield a negative width (2 - 65536 for short) and lose every comparison.
    value_range<short> wide_s(static_cast<short>(-1), static_cast<short>(1));    // width 2
    value_range<short> narrow_s(static_cast<short>(0), static_cast<short>(1));   // width 1
    CHECK(wide_s > narrow_s);
    CHECK(narrow_s < wide_s);
    CHECK(wide_s >= narrow_s);
    CHECK(narrow_s <= wide_s);
    CHECK_FALSE(wide_s < narrow_s);
    CHECK_FALSE(wide_s == narrow_s);

    value_range<int16_t> wide16(static_cast<int16_t>(-1), static_cast<int16_t>(1));
    value_range<int16_t> narrow16(static_cast<int16_t>(0), static_cast<int16_t>(1));
    CHECK(wide16 > narrow16);
    CHECK(narrow16 < wide16);

    value_range<int8_t> wide8(static_cast<int8_t>(-1), static_cast<int8_t>(1));
    value_range<int8_t> narrow8(static_cast<int8_t>(0), static_cast<int8_t>(1));
    CHECK(wide8 > narrow8);
    CHECK(narrow8 < wide8);

    // Cross-zero ranges compared with non-negative ranges.
    CHECK(value_range<int16_t>(static_cast<int16_t>(-1000), static_cast<int16_t>(1000)) >
          value_range<int16_t>(static_cast<int16_t>(0), static_cast<int16_t>(500)));
    CHECK(value_range<int8_t>(static_cast<int8_t>(-100), static_cast<int8_t>(100)) >
          value_range<int8_t>(static_cast<int8_t>(0), static_cast<int8_t>(50)));

    // Full extremes must be wider than any non-negative range.
    value_range<int16_t> full16(std::numeric_limits<int16_t>::min(), std::numeric_limits<int16_t>::max());
    CHECK(full16 > value_range<int16_t>(static_cast<int16_t>(0), static_cast<int16_t>(1)));
    CHECK(full16 > value_range<int16_t>(static_cast<int16_t>(0), std::numeric_limits<int16_t>::max()));

    value_range<int8_t> full8(std::numeric_limits<int8_t>::min(), std::numeric_limits<int8_t>::max());
    CHECK(full8 > value_range<int8_t>(static_cast<int8_t>(0), static_cast<int8_t>(1)));
    CHECK(full8 > value_range<int8_t>(static_cast<int8_t>(0), std::numeric_limits<int8_t>::max()));

    // Wider signed types and small unsigned types remain correct.
    CHECK(value_range<int32_t>(static_cast<int32_t>(-1), static_cast<int32_t>(1)) >
          value_range<int32_t>(static_cast<int32_t>(0), static_cast<int32_t>(1)));
    CHECK(value_range<uint16_t>(static_cast<uint16_t>(0), static_cast<uint16_t>(65535)) >
          value_range<uint16_t>(static_cast<uint16_t>(0), static_cast<uint16_t>(100)));
}
