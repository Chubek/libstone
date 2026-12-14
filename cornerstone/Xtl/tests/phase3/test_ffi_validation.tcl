foreach {sig pointer} {{} 0x0 i 0x i 0x0 i 0x-1 i 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFF i: 0x0 iX: 0x1} {
    if {![catch {ffi_call $sig $pointer}]} {error "accepted invalid FFI call: $sig $pointer"}
}
