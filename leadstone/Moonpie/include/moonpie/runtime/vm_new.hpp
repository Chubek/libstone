#pragma once

// Main VM header that includes all runtime components
#include "value.hpp"
#include "table_impl.hpp"
#include "function_impl.hpp"
#include "environment.hpp"
#include "vm_enhanced.hpp"

namespace moonpie::runtime {
    // Re-export main types for convenience
    using VM = LuaVM;
}

#endif // MOONPIE_RUNTIME_VM_NEW_HPP
