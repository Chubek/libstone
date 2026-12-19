#pragma once
#include "../native/printf/Native.hpp"
#include "../native/terminal/Native.hpp"
#include "../native/math/Native.hpp"
#include "../native/text/Native.hpp"
#include "../native/list/Native.hpp"
#if defined(LIBDSL_FIRESTONE) && LIBDSL_FIRESTONE
#include "../native/firestone/Native.hpp"
#endif

namespace mull::stdlib {
inline void install(Runtime &runtime) {
#if defined(LIBDSL_FIRESTONE) && LIBDSL_FIRESTONE
  installFirestone(runtime);
#endif
  installPrintf(runtime); installTerminal(runtime); installMath(runtime);
  installText(runtime); installList(runtime);
}
}
