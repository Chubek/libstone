#include <archcompute/compute.hpp>

#ifdef ARCHCOMPUTE_CUDA
#include <cuda.h>
#include <dlfcn.h>

#include "archcompute_cuda_image.hpp"

#include <algorithm>
#include <array>
#include <mutex>
#include <stdexcept>
#include <utility>

static_assert(CUDA_VERSION >= 12050, "ArchCompute requires CUDA Toolkit 12.5 or newer");

namespace archcompute {
namespace {
struct CloseDriver {
    void operator()(void* handle) const noexcept { dlclose(handle); }
};

class Driver {
    static void* open() {
        auto* handle = dlopen("libcuda.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!handle) throw std::runtime_error(std::string("cannot load CUDA driver: ") + dlerror());
        return handle;
    }

    std::unique_ptr<void, CloseDriver> library_{open()};

    template<class Fn> Fn load(const char* symbol) const {
        auto* address = dlsym(library_.get(), symbol);
        if (!address) throw std::runtime_error(std::string("CUDA driver is missing ") + symbol);
        return reinterpret_cast<Fn>(address);
    }

public:
    // Use the signatures and versioned ELF symbol names selected by cuda.h.
#define AC_CUDA_STRINGIFY_IMPL(symbol) #symbol
#define AC_CUDA_STRINGIFY(symbol) AC_CUDA_STRINGIFY_IMPL(symbol)
#define AC_CUDA_ENTRY(member, symbol) decltype(&symbol) member = load<decltype(&symbol)>(AC_CUDA_STRINGIFY(symbol))
    AC_CUDA_ENTRY(init, cuInit);
    AC_CUDA_ENTRY(version, cuDriverGetVersion);
    AC_CUDA_ENTRY(error_name, cuGetErrorName);
    AC_CUDA_ENTRY(error_string, cuGetErrorString);
    AC_CUDA_ENTRY(device_count, cuDeviceGetCount);
    AC_CUDA_ENTRY(device_get, cuDeviceGet);
    AC_CUDA_ENTRY(device_attr, cuDeviceGetAttribute);
    AC_CUDA_ENTRY(device_name, cuDeviceGetName);
    AC_CUDA_ENTRY(device_uuid, cuDeviceGetUuid);
    AC_CUDA_ENTRY(device_memory, cuDeviceTotalMem);
    AC_CUDA_ENTRY(ctx_create, cuCtxCreate);
    AC_CUDA_ENTRY(ctx_destroy, cuCtxDestroy);
    AC_CUDA_ENTRY(ctx_push, cuCtxPushCurrent);
    AC_CUDA_ENTRY(ctx_pop, cuCtxPopCurrent);
    AC_CUDA_ENTRY(module_load, cuModuleLoadData);
    AC_CUDA_ENTRY(module_function, cuModuleGetFunction);
    AC_CUDA_ENTRY(mem_alloc, cuMemAlloc);
    AC_CUDA_ENTRY(mem_free, cuMemFree);
    AC_CUDA_ENTRY(upload, cuMemcpyHtoD);
    AC_CUDA_ENTRY(download, cuMemcpyDtoH);
    AC_CUDA_ENTRY(launch, cuLaunchKernel);
#undef AC_CUDA_ENTRY
#undef AC_CUDA_STRINGIFY
#undef AC_CUDA_STRINGIFY_IMPL

    void check(CUresult status, const char* call) const {
        if (status == CUDA_SUCCESS) return;
        const char* name = nullptr;
        const char* detail = nullptr;
        error_name(status, &name);
        error_string(status, &detail);
        throw std::runtime_error(std::string(call) + ": " + (name ? name : "CUDA error") +
            " (" + std::to_string(status) + ")" + (detail ? std::string(": ") + detail : ""));
    }

    int attr(CUdevice device, CUdevice_attribute key) const {
        int value{};
        check(device_attr(&value, key, device), "cuDeviceGetAttribute");
        return value;
    }
};

// CUDA makes a newly created context current, or pushes an existing one onto
// the caller's thread-local stack. Always restore the previous context.
class CurrentContext {
    const Driver& driver_;
    bool active_{true};
public:
    explicit CurrentContext(const Driver& driver) : driver_(driver) {}
    CurrentContext(const CurrentContext&) = delete;
    CurrentContext& operator=(const CurrentContext&) = delete;

    ~CurrentContext() {
        if (active_) {
            CUcontext popped{};
            driver_.ctx_pop(&popped);
        }
    }

    void finish() {
        CUcontext popped{};
        active_ = false;
        driver_.check(driver_.ctx_pop(&popped), "cuCtxPopCurrent");
    }
};

constexpr unsigned block_size = 128;
constexpr unsigned groups_for(unsigned words, unsigned width) {
    return (words + width - 1) / width;
}

class State {
    std::shared_ptr<const Driver> driver_;
    CUdevice device_;
    std::size_t max_words_;
    std::mutex mutex_;
    CUcontext context_{};
    CUfunction vector_kernel_{}, sum_kernel_{};
    std::array<CUdeviceptr, 3> buffers_{};
    std::size_t buffer_bytes_{};

    void reset() noexcept {
        // Destroying our private context releases its modules and allocations.
        if (context_) driver_->ctx_destroy(context_);
        context_ = nullptr;
        vector_kernel_ = sum_kernel_ = nullptr;
        buffers_.fill(0);
        buffer_bytes_ = 0;
    }

    void grow(std::size_t bytes) {
        if (bytes <= buffer_bytes_) return;
        for (auto buffer : buffers_) {
            if (buffer) driver_->check(driver_->mem_free(buffer), "cuMemFree");
        }
        for (auto& buffer : buffers_) {
            driver_->check(driver_->mem_alloc(&buffer, bytes), "cuMemAlloc");
        }
        buffer_bytes_ = bytes;
    }

    CUdeviceptr sum(unsigned count) {
        auto source = buffers_[0], destination = buffers_[2];
        do {
            const auto groups = groups_for(count, 2 * block_size);
            void* args[] = {&source, &destination, &count};
            driver_->check(driver_->launch(sum_kernel_, groups, 1, 1, block_size, 1, 1,
                block_size * sizeof(Word), nullptr, args, nullptr), "cuLaunchKernel ac_sum");
            count = groups;
            std::swap(source, destination);
        } while (count > 1);
        return source;
    }

    void run(Type type, Op op, std::span<const Word> a, std::span<const Word> b, std::span<Word> out) {
        const bool initializing = !context_;
        if (initializing) {
            driver_->check(driver_->ctx_create(&context_, nullptr, CU_CTX_SCHED_AUTO, device_), "cuCtxCreate");
        } else {
            driver_->check(driver_->ctx_push(context_), "cuCtxPushCurrent");
        }
        CurrentContext current(*driver_);
        if (initializing) {
            CUmodule module{};
            driver_->check(driver_->module_load(&module, archcompute_cuda_image), "cuModuleLoadData");
            driver_->check(driver_->module_function(&vector_kernel_, module, "ac_vec"), "cuModuleGetFunction ac_vec");
            driver_->check(driver_->module_function(&sum_kernel_, module, "ac_sum"), "cuModuleGetFunction ac_sum");
        }
        grow(a.size_bytes());
        auto& [x, y, z] = buffers_;
        // The copies and launches use the default stream of this private
        // context. Download completes the operation before host spans expire.
        driver_->check(driver_->upload(x, a.data(), a.size_bytes()), "cuMemcpyHtoD A");
        auto count = static_cast<unsigned>(a.size());
        auto result = z;
        if (op == AC_SUM) {
            result = sum(count);
        } else {
            driver_->check(driver_->upload(y, b.data(), b.size_bytes()), "cuMemcpyHtoD B");
            auto kernel_type = static_cast<unsigned>(type);
            auto kernel_op = static_cast<unsigned>(op);
            void* args[] = {&x, &y, &z, &count, &kernel_type, &kernel_op};
            driver_->check(driver_->launch(vector_kernel_, groups_for(count, block_size), 1, 1,
                block_size, 1, 1, 0, nullptr, args, nullptr), "cuLaunchKernel ac_vec");
        }
        driver_->check(driver_->download(out.data(), result, out.size_bytes()), "cuMemcpyDtoH");
        current.finish();
    }

public:
    State(std::shared_ptr<const Driver> driver, CUdevice device, std::size_t max_words)
        : driver_(std::move(driver)), device_(device), max_words_(max_words) {}
    ~State() { reset(); }

    void dispatch(Type type, Op op, std::span<const Word> a, std::span<const Word> b, std::span<Word> out) {
        if (!valid_operation(type, op) || a.empty() || a.size() > max_words_ ||
            (op == AC_SUM ? (!b.empty() || out.size() != 1) : (b.size() != a.size() || out.size() != a.size())))
            throw std::invalid_argument("invalid CUDA dispatch");
        std::lock_guard lock(mutex_);
        try {
            run(type, op, a, b, out);
        } catch (...) {
            // Report the error to the caller. A subsequent call starts with
            // fresh device state rather than a partially populated cache.
            reset();
            throw;
        }
    }
};

std::string resource_id(const CUuuid& uuid) {
    constexpr char hex[] = "0123456789abcdef";
    std::string id = "cuda.";
    for (unsigned char byte : uuid.bytes) {
        id += hex[byte >> 4];
        id += hex[byte & 15];
    }
    return id;
}
}

bool cuda_available() noexcept { return true; }

std::vector<Provider> cuda_devices() {
    const auto driver = std::make_shared<const Driver>();
    auto status = driver->init(0);
    if (status == CUDA_ERROR_NO_DEVICE) return {};
    driver->check(status, "cuInit");
    int version{};
    driver->check(driver->version(&version), "cuDriverGetVersion");
    if (version < CUDA_VERSION)
        throw std::runtime_error("CUDA driver API " + std::to_string(version) +
            " is older than the device image toolkit API " + std::to_string(CUDA_VERSION));
    int count{};
    driver->check(driver->device_count(&count), "cuDeviceGetCount");
    if (count < 0 || count > 32) throw std::runtime_error("CUDA device count out of range");

    std::vector<Provider> providers;
    for (int ordinal = 0; ordinal < count; ++ordinal) {
        CUdevice device{};
        driver->check(driver->device_get(&device, ordinal), "cuDeviceGet");
        const auto major = driver->attr(device, CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MAJOR);
        const auto minor = driver->attr(device, CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MINOR);
        if (major < 7 || (major == 7 && minor < 5) ||
            driver->attr(device, CU_DEVICE_ATTRIBUTE_COMPUTE_MODE) == CU_COMPUTEMODE_PROHIBITED) continue;

        CUuuid uuid{};
        char name[256]{};
        std::size_t memory{};
        driver->check(driver->device_uuid(&uuid, device), "cuDeviceGetUuid");
        driver->check(driver->device_name(name, sizeof(name), device), "cuDeviceGetName");
        driver->check(driver->device_memory(&memory, device), "cuDeviceTotalMem");
        Resource resource;
        resource.id = resource_id(uuid);
        resource.domain = "gpu." + resource.id.substr(sizeof("cuda.") - 1);
        resource.label = name;
        resource.kind = AC_GPU;
        resource.access = AC_RUNTIME;
        resource.type_mask |= AC_TYPE_BIT(AC_F32);
        resource.memory_bytes = memory;
        resource.max_words = std::min<std::uint64_t>(memory / (3 * sizeof(Word)), 1u << 24);
        resource.latency_ns = 50000;
        resource.ns_per_word = 1;
        resource.transfer_ns_per_word = 2;
        validate_resource(resource);
        auto state = std::make_shared<State>(driver, device, resource.max_words);
        providers.push_back({std::move(resource), [state](Type type, Op op, std::span<const Word> a,
            std::span<const Word> b, std::span<Word> out) { state->dispatch(type, op, a, b, out); }});
    }
    if (count && providers.empty())
        throw std::runtime_error("no eligible CUDA device: compute capability 7.5+ and an enabled compute mode required");
    return providers;
}
} // namespace archcompute
#else
namespace archcompute {
bool cuda_available() noexcept { return false; }
std::vector<Provider> cuda_devices() { return {}; }
}
#endif
