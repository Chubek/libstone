-- Explicit, test-only adapter around a host-provided function.
return { add = function(a, b) return kernel_add(a, b) end }
