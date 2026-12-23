// Regression test: including <mmutilspp/numeric/value_range.h> must keep any
// min/max function-like macros that were defined before the include (the
// <windows.h> style) usable, not leave them expanding to a dead token.
//
// Catch2 and the standard headers value_range.h pulls in are included first,
// so the only thing the macro-defining TU still exercises is the header's own
// save/restore logic. The macro is only spelled inside a stringification, so a
// broken restore shows up as a failing CHECK instead of a compile error.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <limits>
#include <type_traits>
#include <utility>

#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))

#include <mmutilspp/numeric/value_range.h>

#include <string>

#define MMU_TEST_STRINGIFY_IMPL(x) #x
#define MMU_TEST_STRINGIFY(x) MMU_TEST_STRINGIFY_IMPL(x)

TEST_CASE("value_range header preserves user min and max macros", "[value_range]") {
    CHECK(std::string(MMU_TEST_STRINGIFY(max(1, 2))) == "(((1) > (2)) ? (1) : (2))");
    CHECK(std::string(MMU_TEST_STRINGIFY(min(1, 2))) == "(((1) < (2)) ? (1) : (2))");
}
