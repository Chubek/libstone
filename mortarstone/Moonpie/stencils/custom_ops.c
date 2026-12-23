// Custom operations compiled as stencils
// These will be extracted via ELFIO and injected into Xbyak output

__attribute__((used))
int moonpie_stencil_fast_add(int a, int b) {
    return a + b;
}

__attribute__((used))
long moonpie_stencil_fast_multiply(long a, long b) {
    return a * b;
}
