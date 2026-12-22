int xtl_ffi_add(int a, int b) {
    return a + b;
}

const char *xtl_ffi_echo(const char *s) {
    return s;
}
float xtl_ffi_half(float x) { return x * 0.5f; }
short xtl_ffi_short(short x) { return (short)(x + 1); }
long xtl_ffi_long(long x) { return x + 1; }
