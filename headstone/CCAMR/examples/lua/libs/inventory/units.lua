local lib = {}

function lib.total(crates: Int64, items_per_crate: Int64): Int64
    return crates * items_per_crate
end

return {lib = lib}
