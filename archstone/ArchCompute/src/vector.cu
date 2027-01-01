#include <archcompute/compute.h>
#include <cuda.h>

#if CUDA_VERSION != (__CUDACC_VER_MAJOR__ * 1000 + __CUDACC_VER_MINOR__ * 10)
#error "ArchCompute requires CUDA headers matching the nvcc major and minor versions"
#endif

extern "C" __global__ void ac_vec(const uint32_t* a, const uint32_t* b, uint32_t* out,
                                  unsigned count, unsigned type, unsigned op) {
    const unsigned i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i >= count) return;
    const uint32_t x = a[i], y = b[i];
    uint32_t value = 0;
    if (type == AC_F32) {
        const float p = __uint_as_float(x), q = __uint_as_float(y);
        float result = 0;
        switch (op) {
        case AC_ADD: result = __fadd_rn(p, q); break;
        case AC_SUB: result = __fsub_rn(p, q); break;
        case AC_MUL: result = __fmul_rn(p, q); break;
        default: break;
        }
        value = __float_as_uint(result);
    } else {
        switch (op) {
        case AC_ADD: value = x + y; break;
        case AC_SUB: value = x - y; break;
        case AC_MUL: value = x * y; break;
        case AC_AND: value = x & y; break;
        case AC_OR: value = x | y; break;
        case AC_XOR: value = x ^ y; break;
        case AC_MIN: value = x < y ? x : y; break;
        case AC_MAX: value = x > y ? x : y; break;
        default: break;
        }
    }
    out[i] = value;
}

extern "C" __global__ void ac_sum(const uint32_t* input, uint32_t* partials, unsigned count) {
    extern __shared__ uint32_t words[];
    const unsigned lane = threadIdx.x, width = blockDim.x;
    const unsigned first = blockIdx.x * (2 * width) + lane;
    uint32_t value = first < count ? input[first] : 0;
    if (first + width < count) value += input[first + width];
    words[lane] = value;
    __syncthreads();
    for (unsigned stride = width / 2; stride > 0; stride /= 2) {
        if (lane < stride) words[lane] += words[lane + stride];
        __syncthreads();
    }
    if (lane == 0) partials[blockIdx.x] = words[0];
}
