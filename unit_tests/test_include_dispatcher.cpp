// Compile-only guard: dispatcher.hpp must be usable on its own.
//
// Nothing else is included here on purpose. If the header ever relies on a
// transitive include (<memory>, <cstddef> in this case), this translation unit
// stops compiling instead of the problem staying hidden until an unrelated
// dependency changes its own includes.
#include <mmutilspp/thrd/dispatcher.hpp>
