#include "Backend.hpp"
#include "AMD64.hpp"

#include <cstring>
#include <stdexcept>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace jiterati::be {
namespace {

class ByteBufferAssembler final : public AssemblerContext {
public:
    void emit_bytes(void const* data, std::size_t len) override {
        auto const* bytes = static_cast<unsigned char const*>(data);
        buffer_.insert(buffer_.end(), bytes, bytes + len);
    }

    std::size_t offset() const override { return buffer_.size(); }
    void bind_label(uint32_t label_id) override { (void)label_id; }
    void reloc_label(uint32_t label_id, std::ptrdiff_t addend) override { (void)label_id; (void)addend; }
    void reloc_function(std::string const& name, std::ptrdiff_t addend) override { (void)name; (void)addend; }

private:
    std::vector<unsigned char> buffer_;
};

class SysVABI final : public ABI {
public:
    int num_arg_regs() const override { return 6; }
    int arg_reg(std::size_t i) const override { return i < 6 ? static_cast<int>(i) : -1; }
    int ret_reg() const override { return 0; }
    std::set<int> callee_saved_regs() const override { return { 3, 12, 13, 14, 15 }; }
    std::set<int> caller_saved_regs() const override { return { 0, 1, 2, 6, 7, 8, 9, 10, 11 }; }
    std::size_t stack_alignment() const override { return 16; }
};

class TrivialAllocator final : public RegAllocator {
public:
    std::vector<int> allocate(Function& fn, int num_physical_regs, std::vector<int>* out_spill_slots) override {
        std::vector<int> result(fn.instr_storage().size() + fn.param_count() + 1, -1);
        for (std::size_t i = 0; i < result.size() && i < static_cast<std::size_t>(num_physical_regs); ++i) {
            result[i] = static_cast<int>(i);
        }
        if (out_spill_slots) out_spill_slots->assign(result.size(), -1);
        return result;
    }
};

void* allocate_executable(std::vector<unsigned char> const& code, std::size_t& allocation_size) {
    allocation_size = code.size();
#if defined(_WIN32)
    void* memory = VirtualAlloc(nullptr, allocation_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!memory) throw std::runtime_error("VirtualAlloc failed for executable memory");
    std::memcpy(memory, code.data(), code.size());
    DWORD old_protection = 0;
    if (!VirtualProtect(memory, allocation_size, PAGE_EXECUTE_READ, &old_protection) ||
        !FlushInstructionCache(GetCurrentProcess(), memory, code.size())) {
        VirtualFree(memory, 0, MEM_RELEASE);
        throw std::runtime_error("failed to make AMD64 code executable");
    }
    return memory;
#else
    long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0) page_size = 4096;
    allocation_size = ((code.size() + static_cast<std::size_t>(page_size) - 1) / static_cast<std::size_t>(page_size)) * static_cast<std::size_t>(page_size);
    void* memory = mmap(nullptr, allocation_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (memory == MAP_FAILED) throw std::runtime_error("mmap failed for executable memory");
    std::memcpy(memory, code.data(), code.size());
    if (mprotect(memory, allocation_size, PROT_READ | PROT_EXEC) != 0) {
        munmap(memory, allocation_size);
        throw std::runtime_error("mprotect failed for executable memory");
    }
    return memory;
#endif
}

CompiledFunction::Deleter executable_deleter() {
    return [](void* base, std::size_t size) {
#if defined(_WIN32)
        (void)size;
        if (base) VirtualFree(base, 0, MEM_RELEASE);
#else
        if (base && size != 0) munmap(base, size);
#endif
    };
}

} // namespace

std::unique_ptr<CompiledFunction> amd64::install_code(MachineFunction const& fn) {
#if !defined(__x86_64__) && !defined(_M_X64)
    throw std::runtime_error("amd64: executable JIT requires an AMD64 host");
#endif
    auto code = emit_code(fn);
    std::size_t code_size = code.size();
    std::size_t allocation_size = 0;
    auto deleter = executable_deleter();
    void* memory = allocate_executable(code, allocation_size);
    std::unique_ptr<CompiledFunction> result;
    try {
        result = std::make_unique<CompiledFunction>(memory, allocation_size, deleter);
    } catch (...) {
        deleter(memory, allocation_size);
        throw;
    }
    result->set_code_size(code_size);
    return result;
}

std::unique_ptr<CompiledFunction> AMD64Backend::compile_function(Function& fn) {
    return compile_machine_function(fn, *find_backend_pipeline("amd64"));
}

std::string AMD64Backend::emit_assembly(Function& fn) {
    return emit_machine_assembly({fn.name(), {lower_to_machine_ir(fn)}}, *find_backend_pipeline("amd64"));
}

std::unique_ptr<AssemblerContext> AMD64Backend::create_assembler_context() {
    return std::make_unique<ByteBufferAssembler>();
}

ABI& AMD64Backend::abi() {
    static SysVABI abi;
    return abi;
}

RegAllocator& AMD64Backend::allocator() {
    static TrivialAllocator allocator;
    return allocator;
}

} // namespace jiterati::be
