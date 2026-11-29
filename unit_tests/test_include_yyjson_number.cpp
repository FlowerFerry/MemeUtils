// Compile-only guard: yyjson/number.h must be usable on its own.
//
// Nothing else is included here on purpose -- not even yyjson.h, which the
// header is expected to pull in itself. If it ever relies on a transitive
// include (<string>, <cstring> in this case), this translation unit stops
// compiling instead of the problem staying hidden until an unrelated
// dependency changes its own includes.
#include <mmutilspp/openext/yyjson/number.h>
