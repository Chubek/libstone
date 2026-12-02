// Native amd64 backend: real machine bytes, W^X execution, reference-VM
// differential checks, exact representative encodings, a step-limit exit, an
// arithmetic-error exit and an unsupported-program refusal.
#include "ccamr/backends.hpp"
#include "ccamr/native_amd64.hpp"
#include "ccamr/vm.hpp"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using namespace ccamr;

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

static std::string show(Value value) {
    std::string text;
    if (value_tostring(value, text)) return text;
    return std::string("<") + value.type() + ">";
}

static bool contains(const std::vector<std::uint8_t>& code,
                     const std::vector<std::uint8_t>& needle) {
    if (needle.empty() || code.size() < needle.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= code.size(); ++i) {
        bool same = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (code[i + j] != needle[j]) { same = false; break; }
        }
        if (same) return true;
    }
    return false;
}

static native_amd64::NativeModule compile_native(const char* source) {
    const Program program = compile(source);
    return native_amd64::NativeModule::compile(program);
}

static void compare_with_vm(const char* source) {
    const Program program = compile(source);
    native_amd64::NativeModule module =
        native_amd64::NativeModule::compile(program);
    if (!module.supported()) {
        std::fprintf(stderr, "FAIL: native refused '%s': %s\n", source,
                     module.error().c_str());
        ++failures;
        return;
    }
    const native_amd64::NativeModule::Execution native =
        module.execute(std::vector<Value>{});
    Value reference;
    try {
        reference = run(source);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL: reference VM rejected '%s': %s\n", source,
                     error.what());
        ++failures;
        return;
    }
    if (!native.ok) {
        std::fprintf(stderr, "FAIL: native '%s' failed: %s\n", source,
                     native.error.c_str());
        ++failures;
        return;
    }
    if (native.results.empty()) {
        std::fprintf(stderr, "FAIL: native '%s' returned no value\n", source);
        ++failures;
        return;
    }
    const std::string got = show(native.results[0]);
    const std::string want = show(reference);
    if (got != want) {
        std::fprintf(stderr, "FAIL: '%s' native=%s vm=%s\n", source, got.c_str(),
                     want.c_str());
        ++failures;
    } else if (native.steps == 0) {
        std::fprintf(stderr, "FAIL: '%s' ran without counting a step\n", source);
        ++failures;
    }
}

static void check_encodings() {
    const auto examples = native_amd64::encoding_examples();
    check(examples.size() == 11, "encoding example count");
    const native_amd64::NativeEncoding* add = nullptr;
    for (const auto& example : examples) {
        if (std::string(example.name) == "add rax,[r14+0x10]") add = &example;
    }
    check(add != nullptr, "add encoding example exists");
    if (add != nullptr) {
        check((*add).bytes == std::vector<std::uint8_t>({0x49, 0x03, 0x84, 0x26,
                                                        0x10, 0x00, 0x00, 0x00}),
              "EXACT: add rax,[r14+0x10] = 49 03 84 26 10 00 00 00");
    }

    const auto int_add = compile_native("return 1+2");
    check(int_add.supported(), "integer add compiles");
    if (int_add.supported()) {
        const auto& code = int_add.functions()[0].code;
        check(contains(code, {0x49, 0x03, 0x84, 0x26}), "REX.W add rax,[r14+disp32] present");
        check(contains(code, {0x53, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57}),
              "SysV callee-saved prologue present");
        check(!code.empty() && code.back() == 0xc3, "emitted function ends in ret");
    }
    const auto int_sub = compile_native("return 1-2");
    if (int_sub.supported()) {
        check(contains(int_sub.functions()[0].code, {0x49, 0x2b, 0x84, 0x26}),
              "REX.W sub rax,[r14+disp32] present");
    }
    const auto int_mul = compile_native("return 3*4");
    if (int_mul.supported()) {
        check(contains(int_mul.functions()[0].code, {0x48, 0x0f, 0xaf}),
              "REX.W imul rax,r/m64 present");
    }
    const auto float_mul = compile_native("return 1.5*2.0");
    if (float_mul.supported()) {
        check(contains(float_mul.functions()[0].code,
                       {0xf2, 0x41, 0x0f, 0x10, 0x84, 0x26}),
              "movsd xmm0,[r14+disp32] present");
        check(contains(float_mul.functions()[0].code, {0xf2, 0x0f, 0x59, 0xc1}),
              "mulsd xmm0,xmm1 present");
    }
    const auto compare = compile_native("return 1<2");
    if (compare.supported()) {
        check(contains(compare.functions()[0].code, {0x48, 0x39}),
              "REX.W cmp r64,r64 present");
        check(contains(compare.functions()[0].code, {0x0f, 0x9c, 0xc0}),
              "setl al present");
    }
    const auto unary = compile_native("return -5");
    if (unary.supported()) {
        check(contains(unary.functions()[0].code, {0x48, 0xf7, 0xd8}),
              "neg rax present");
    }
    const auto call = compile_native("local function f() return 7 end return f()");
    if (call.supported()) {
        check(contains(call.functions()[0].code, {0xff, 0xe0}), "tail jump through rax present");
        check(contains(call.functions()[0].code, {0xc3}), "ret present");
    }
}

static void check_limits_and_errors() {
    const Program program = compile("local i=0 while true do i=i+1 end return i");
    native_amd64::NativeModule module = native_amd64::NativeModule::compile(program);
    check(module.supported(), "unbounded loop lowers to native");
    if (module.supported()) {
        Limits limits;
        limits.instructions = 100;
        const auto execution = module.execute(std::vector<Value>{}, limits);
        check(!execution.ok, "step limit stops the native loop");
        check(execution.status == native_amd64::NativeStatus::limit,
              "step limit status is limit");
        check(execution.steps > 100, "step limit was actually observed");
    }

    const Program divide = compile("return 1 // 0");
    native_amd64::NativeModule zero = native_amd64::NativeModule::compile(divide);
    check(zero.supported(), "division helper program lowers");
    if (zero.supported()) {
        const auto execution = zero.execute(std::vector<Value>{});
        check(!execution.ok, "divide-by-zero exits via the error path");
        check(execution.status == native_amd64::NativeStatus::arithmetic_error,
              "divide-by-zero status is arithmetic_error");
        check(!execution.error.empty(), "divide-by-zero carries a message");
    }

    Program raised = compile("return 42");
    Prototype& prototype = raised.functions[0];
    prototype.code.clear();
    prototype.spans.clear();
    Instruction load{};
    load.op = CCAMR_OP_LOADK;
    load.a = 0;
    load.b = 0;
    prototype.code.push_back(load);
    prototype.spans.push_back(Span{});
    Instruction error{};
    error.op = CCAMR_OP_ERROR;
    error.a = 0;
    prototype.code.push_back(error);
    prototype.spans.push_back(Span{});
    Instruction ret{};
    ret.op = CCAMR_OP_RETURN;
    ret.a = 0;
    ret.b = 0;
    prototype.code.push_back(ret);
    prototype.spans.push_back(Span{});
    verify(raised);
    native_amd64::NativeModule error_module =
        native_amd64::NativeModule::compile(raised);
    check(error_module.supported(), "hand-built ERROR program lowers");
    if (error_module.supported()) {
        const auto execution = error_module.execute(std::vector<Value>{});
        check(!execution.ok, "ERROR exits through the native error hook");
        check(execution.status == native_amd64::NativeStatus::raised,
              "ERROR status is raised");
        check(execution.error == "42", "ERROR formats the integer operand");
    }

    for (const char* source : {"return {1,2}", "return 'not native'",
                               "return string.sub('x',1)"}) {
        native_amd64::NativeModule refused = compile_native(source);
        check(!refused.supported(), "unsupported program is refused at compile time");
        check(!refused.error().empty(), "refusal carries a precise reason");
        const auto execution = refused.execute(std::vector<Value>{});
        check(!execution.ok, "refused program cannot execute");
    }
    const auto numeric_for = compile_native("for i = 1, 2 do end");
    check(!numeric_for.supported() && numeric_for.error().find("FORPREP") != std::string::npos,
          "numeric for rejected before amd64 lowering");
}

static void check_backend_status() {
    if (!native_amd64::host_supports_jit()) {
        Target target;
        target.backend = Backend::native;
        target.architecture = Architecture::amd64;
        target.triple = "x86_64-unknown-linux-gnu";
        check(!backend_status(target).available, "amd64 unavailable off Linux x86-64");
        return;
    }
    Target explicit_target;
    explicit_target.backend = Backend::native;
    explicit_target.architecture = Architecture::amd64;
    explicit_target.triple = "x86_64-unknown-linux-gnu";
    const BackendStatus explicit_status = backend_status(explicit_target);
    check(explicit_status.available, "explicit amd64 target is available");
    check(explicit_status.readiness == Readiness::prototype,
          "amd64 readiness is prototype");
    check(explicit_status.detail.find("verified-bytecode subset") != std::string::npos,
          "amd64 detail names the documented subset");
    check(!explicit_status.blockers.empty(), "amd64 lists its blockers");

    Target implicit_target = explicit_target;
    implicit_target.triple.clear();
    check(!backend_status(implicit_target).available,
          "empty/default target does not claim host JIT");

    Target aarch64;
    aarch64.backend = Backend::native;
    aarch64.architecture = Architecture::aarch64;
    aarch64.triple = "aarch64-unknown-linux-gnu";
    check(!backend_status(aarch64).available, "aarch64 remains unavailable");
    Target riscv;
    riscv.backend = Backend::native;
    riscv.architecture = Architecture::riscv64;
    riscv.triple = "riscv64-unknown-linux-gnu";
    check(!backend_status(riscv).available, "riscv64 remains unavailable");
    check(backend_report().find("native triple=x86_64-unknown-linux-gnu available=true") !=
              std::string::npos,
          "report exposes the explicit amd64 prototype");
    check(backend_report().find("native aarch64 available=false") != std::string::npos,
          "report keeps aarch64 unavailable");
}

// ---------------------------------------------------------------------------
// Object-level evidence: parse the emitter's relocatable ELF64 independently.
// This is a *reader*, not the writer's internal view: it walks the file, the
// section headers, the symbol table and the RELA entries by themselves.
// ---------------------------------------------------------------------------
namespace elf {

struct Section {
    std::string name;
    std::uint32_t type = 0;
    std::uint64_t flags = 0;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::uint32_t link = 0;
    std::uint32_t info = 0;
    std::uint64_t align = 0;
    std::uint64_t entsize = 0;
    bool live() const { return type != 8; }  // SHT_NOBITS occupies no file bytes
};

struct Symbol {
    std::string name;
    std::uint8_t info = 0;
    std::uint16_t section = 0;
    std::uint64_t value = 0;
    std::uint64_t size = 0;
    std::uint8_t bind() const { return static_cast<std::uint8_t>(info >> 4); }
    std::uint8_t type() const { return static_cast<std::uint8_t>(info & 0x0f); }
};

struct Rela {
    std::uint64_t offset = 0;
    std::uint32_t type = 0;
    std::uint32_t symbol = 0;
    std::int64_t addend = 0;
};

inline std::uint16_t u16(const std::vector<std::uint8_t>& b, std::size_t o) {
    return static_cast<std::uint16_t>(b[o] | (b[o + 1] << 8));
}
inline std::uint32_t u32(const std::vector<std::uint8_t>& b, std::size_t o) {
    return static_cast<std::uint32_t>(u16(b, o)) | (static_cast<std::uint32_t>(u16(b, o + 2)) << 16);
}
inline std::uint64_t u64(const std::vector<std::uint8_t>& b, std::size_t o) {
    return static_cast<std::uint64_t>(u32(b, o)) | (static_cast<std::uint64_t>(u32(b, o + 4)) << 32);
}
inline std::string text(const std::vector<std::uint8_t>& b, std::size_t start, std::size_t limit) {
    std::string out;
    for (std::size_t i = start; i < limit && i < b.size() && b[i] != 0; ++i)
        out.push_back(static_cast<char>(b[i]));
    return out;
}

struct Image {
    bool ok = false;
    std::uint16_t type = 0;
    std::uint16_t machine = 0;
    std::uint64_t shoff = 0;
    std::uint16_t shentsize = 0;
    std::uint16_t shnum = 0;
    std::uint16_t shstrndx = 0;
    std::vector<Section> sections;
    std::vector<Symbol> symbols;
    std::vector<Rela> rela;
    const Section* find(const std::string& name) const {
        for (const Section& section : sections)
            if (section.name == name) return &section;
        return nullptr;
    }
    std::vector<std::uint8_t> bytes_of(const Section& section,
                                       const std::vector<std::uint8_t>& file) const {
        return std::vector<std::uint8_t>(file.begin() + static_cast<std::ptrdiff_t>(section.offset),
                                         file.begin() + static_cast<std::ptrdiff_t>(section.offset + section.size));
    }
};

inline Image parse(const std::vector<std::uint8_t>& file) {
    Image image;
    if (file.size() < 64) return image;
    if (file[0] != 0x7f || file[1] != 'E' || file[2] != 'L' || file[3] != 'F') return image;
    if (file[4] != 2 || file[5] != 1 || file[6] != 1) return image;  // 64-bit, LSB, EV_CURRENT
    image.type = u16(file, 16);
    image.machine = u16(file, 18);
    image.shoff = u64(file, 40);
    image.shentsize = u16(file, 58);
    image.shnum = u16(file, 60);
    image.shstrndx = u16(file, 62);
    if (image.shentsize != 64 || image.shnum == 0) return image;
    if (image.shoff + std::uint64_t{image.shnum} * 64 > file.size()) return image;
    std::vector<Section>& sections = image.sections;
    sections.resize(image.shnum);
    for (std::uint16_t i = 0; i < image.shnum; ++i) {
        const std::size_t base = static_cast<std::size_t>(image.shoff) + i * 64u;
        Section& section = sections[i];
        section.type = u32(file, base + 4);
        section.flags = u64(file, base + 8);
        section.offset = u64(file, base + 24);
        section.size = u64(file, base + 32);
        section.link = u32(file, base + 40);
        section.info = u32(file, base + 44);
        section.align = u64(file, base + 48);
        section.entsize = u64(file, base + 56);
        if (section.live() && section.offset + section.size > file.size()) return Image{};
    }
    if (image.shstrndx >= sections.size()) return image;
    const Section& names = sections[image.shstrndx];
    if (names.type != 3) return image;
    for (std::uint16_t i = 0; i < image.shnum; ++i) {
        const std::uint32_t name_offset = u32(file, static_cast<std::size_t>(image.shoff) + i * 64u);
        sections[i].name = text(file, static_cast<std::size_t>(names.offset) + name_offset,
                                static_cast<std::size_t>(names.offset + names.size));
    }
    for (const Section& section : sections) {
        if (section.type == 2 /*SHT_SYMTAB*/) {
            if (section.link >= sections.size() || section.entsize != 24) return Image{};
            const Section& strings = sections[section.link];
            for (std::uint64_t offset = 0; offset + 24 <= section.size; offset += 24) {
                const std::size_t base = static_cast<std::size_t>(section.offset + offset);
                Symbol symbol;
                symbol.info = file[base + 4];
                symbol.section = u16(file, base + 6);
                symbol.value = u64(file, base + 8);
                symbol.size = u64(file, base + 16);
                symbol.name = text(file, static_cast<std::size_t>(strings.offset) + u32(file, base),
                                   static_cast<std::size_t>(strings.offset + strings.size));
                image.symbols.push_back(std::move(symbol));
            }
        } else if (section.type == 4 /*SHT_RELA*/) {
            if (section.entsize != 24) return Image{};
            for (std::uint64_t offset = 0; offset + 24 <= section.size; offset += 24) {
                const std::size_t base = static_cast<std::size_t>(section.offset + offset);
                Rela entry;
                entry.offset = u64(file, base);
                entry.type = static_cast<std::uint32_t>(u64(file, base + 8) & 0xffffffffu);
                entry.symbol = static_cast<std::uint32_t>(u64(file, base + 8) >> 32);
                entry.addend = static_cast<std::int64_t>(u64(file, base + 16));
                image.rela.push_back(entry);
            }
        }
    }
    image.ok = true;
    return image;
}

}  // namespace elf

static const elf::Symbol* find_symbol(const elf::Image& image, const std::string& name) {
    for (const elf::Symbol& symbol : image.symbols)
        if (symbol.name == name) return &symbol;
    return nullptr;
}

static void check_relocatable_object() {
    const Program program = compile("return (1 + 2) * 3");
    const native_amd64::NativeModule module = native_amd64::NativeModule::compile(program);
    if (!module.supported()) {
        std::printf("native_test: object emission needs the amd64 emitter, skipping\n");
        return;
    }
    const native_amd64::native_object::ObjectImage emitted =
        native_amd64::native_object::emit_relocatable(program);
    check(emitted.ok, "relocatable object emitted");
    if (!emitted.ok) {
        std::fprintf(stderr, "FAIL: object emission error: %s\n", emitted.error.c_str());
        return;
    }
    const elf::Image parsed = elf::parse(emitted.elf);
    check(parsed.ok, "object parses as ELF64");
    if (!parsed.ok) return;
    check(parsed.type == 1, "object is ET_REL");
    check(parsed.machine == 62, "object is EM_X86_64");
    check(parsed.shnum >= 8, "object has the expected section count");
    check(emitted.elf.size() > 100, "object has file contents");

    const elf::Section* text_section = parsed.find(".text");
    const elf::Section* rodata = parsed.find(".rodata");
    const elf::Section* data = parsed.find(".data");
    const elf::Section* rela = parsed.find(".rela.text");
    const elf::Section* symtab = parsed.find(".symtab");
    check(text_section != nullptr && rodata != nullptr && data != nullptr, "sections exist");
    check(rela != nullptr && symtab != nullptr, "relocation and symbol sections exist");
    if (text_section == nullptr || rodata == nullptr || data == nullptr || rela == nullptr ||
        symtab == nullptr)
        return;
    check(text_section->type == 1 && (text_section->flags & 0x6) == 0x6,
          ".text is PROGBITS ALLOC|EXECINSTR");
    check(text_section->align == 16, ".text is 16-byte aligned");
    check(data->type == 1 && (data->flags & 0x3) == 0x3, ".data is PROGBITS ALLOC|WRITE");
    check(rela->type == 4 && rela->entsize == 24, ".rela.text is SHT_RELA/24 bytes");
    check(parsed.sections[rela->info].name == ".text", "rela.text targets .text");
    check(parsed.sections[rela->link].name == ".symtab", "rela.text links the symbol table");
    check(symtab->entsize == 24 && parsed.sections[symtab->link].name == ".strtab",
          "symtab links .strtab");

    const std::vector<std::uint8_t> text = parsed.bytes_of(*text_section, emitted.elf);
    check(text.size() >= 24, ".text has the entry wrapper");
    check(text.size() == emitted.text.size(), "emitted text matches the section size");
    check(text[0] == 0x55 && text[1] == 0x48 && text[2] == 0x89 && text[3] == 0xe5,
          "entry starts with push rbp; mov rbp,rsp");
    check(text[emitted.entry_size - 5] == 0x48 && text[emitted.entry_size - 4] == 0x89 &&
              text[emitted.entry_size - 3] == 0xec && text[emitted.entry_size - 2] == 0x5d &&
              text[emitted.entry_size - 1] == 0xc3,
          "the wrapper ends with mov rsp,rbp; pop rbp; ret");
    const std::vector<std::uint8_t> body = parsed.bytes_of(*rodata, emitted.elf);
    check(body.size() == std::string("ccamr-amd64-object/1").size() + 1, "banner lives in .rodata");
    check(body.size() > 1 && body.back() == 0, "banner is NUL terminated");
    const std::vector<std::uint8_t> abi = parsed.bytes_of(*data, emitted.elf);
    check(abi.size() == 16, ".data holds the 16-byte ABI record");
    check(std::string(abi.begin(), abi.begin() + 8) == "CCAMRA64", "ABI record magic");

    // Symbol table: file/section/local plus the four globals and one undefined.
    check(!parsed.symbols.empty() && parsed.symbols[0].name.empty(), "symbol 0 is the null entry");
    check(parsed.symbols.size() == emitted.symbols.size(), "symbol count matches the emitter");
    const elf::Symbol* entry = find_symbol(parsed, "ccamr_native_entry");
    const elf::Symbol* lowered = find_symbol(parsed, "ccamr_native_program");
    const elf::Symbol* abi_symbol = find_symbol(parsed, "ccamr_native_abi");
    const elf::Symbol* banner_symbol = find_symbol(parsed, "ccamr_native_banner");
    const elf::Symbol* external = find_symbol(parsed, "ccamr_native_arith_impl");
    check(entry != nullptr && entry->type() == 2 && entry->bind() == 1 &&
              entry->size == emitted.entry_size &&
              entry->section == emitted.text_section && entry->value == 0,
          "ccamr_native_entry is a global function at .text+0");
    check(lowered != nullptr && lowered->type() == 2 && lowered->value == emitted.program_offset &&
              lowered->size == module.image().size(),
          "ccamr_native_program is the lowered image");
    check(abi_symbol != nullptr && abi_symbol->type() == 1 && abi_symbol->section == 3 &&
              abi_symbol->size == 16,
          "ccamr_native_abi is a 16-byte object in .data");
    check(banner_symbol != nullptr && banner_symbol->type() == 1 && banner_symbol->section == 2,
          "ccamr_native_banner is an object in .rodata");
    check(external != nullptr && external->section == 0 && external->bind() == 1,
          "the runtime helper is an undefined global");
    check(parsed.symbols.size() > 1 && parsed.symbols[1].type() == 4, "a STT_FILE entry is present");
    check(emitted.entry_size == 24, "the documented entry wrapper is 24 bytes");

    // Relocations: one PC-relative rodata reference, one PLT-relative call.
    check(parsed.rela.size() == 2, "two RELA entries");
    if (parsed.rela.size() == 2) {
        const elf::Rela& first = parsed.rela[0];
        const elf::Rela& second = parsed.rela[1];
        check(first.type == 2 && first.addend == -4, "first relocation is R_X86_64_PC32/-4");
        check(second.type == 4 && second.addend == -4, "second relocation is R_X86_64_PLT32/-4");
        check(first.symbol < parsed.symbols.size() &&
                  parsed.symbols[first.symbol].name == "ccamr_native_banner",
              "PC32 relocation names the rodata banner");
        check(second.symbol < parsed.symbols.size() &&
                  parsed.symbols[second.symbol].name == "ccamr_native_arith_impl",
              "PLT32 relocation names the undefined helper");
        check(first.offset + 4 <= text.size() && second.offset + 4 <= text.size(),
              "relocation fields lie inside .text");
        // The relocation *target* field is zero in the object: the linker adds it.
        check(text[first.offset] == 0 && text[first.offset + 1] == 0 &&
                  text[first.offset + 2] == 0 && text[first.offset + 3] == 0,
              "PC32 field is unrelocated");
        check(text[second.offset] == 0 && text[second.offset + 1] == 0 &&
                  text[second.offset + 2] == 0 && text[second.offset + 3] == 0,
              "PLT32 field is unrelocated");
        // The call opcode must precede the relocation field.
        check(text[second.offset - 1] == 0xe8, "PLT32 relocation follows a call opcode");
        check(text[first.offset - 3] == 0x48 && text[first.offset - 2] == 0x8d &&
                  text[first.offset - 1] == 0x05,
              "PC32 relocation follows lea rax,[rip+disp]");
    }
    check(text.size() >= emitted.program_offset + module.image().size(),
          "lowered image fits in .text");
    {
        const std::vector<std::uint8_t> in_text(
            text.begin() + static_cast<std::ptrdiff_t>(emitted.program_offset),
            text.begin() + static_cast<std::ptrdiff_t>(emitted.program_offset + module.image().size()));
        check(in_text == module.image(), "lowered machine bytes are embedded verbatim");
    }

    // Determinism and option sensitivity.
    const native_amd64::native_object::ObjectImage again =
        native_amd64::native_object::emit_relocatable(program);
    check(again.ok && again.elf == emitted.elf, "object emission is deterministic");
    native_amd64::native_object::ObjectOptions options;
    options.banner = "ccamr-amd64-object/1-alt";
    const native_amd64::native_object::ObjectImage custom =
        native_amd64::native_object::emit_relocatable(program, Limits{}, options);
    check(custom.ok && custom.elf != emitted.elf, "banner option changes the object");
    check(custom.rodata.size() == options.banner.size() + 1, "custom banner size recorded");

    // Refusal parity with the in-process emitter: an unsupported program is not
    // silently objectified either.
    const native_amd64::native_object::ObjectImage refused =
        native_amd64::native_object::emit_relocatable(compile("return 'text'"));
    check(!refused.ok && !refused.error.empty(), "unsupported program is refused with a reason");
}

int main() {
    check_encodings();
    check_limits_and_errors();
    check_backend_status();

    if (native_amd64::host_supports_jit()) {
        const char* corpus[] = {
            "return 1+2*3",
            "return 9223372036854775807 + 1",
            "return -9223372036854775807 - 2",
            "return 3037000500 * 3037000500",
            "return 1.5*2.0",
            "return 10.0/4.0",
            "return 7/2",
            "return 3//2",
            "return 7%3",
            "return 2^3",
            "return -5",
            "return 5&3",
            "return 5|2",
            "return 5~1",
            "return 1<<4",
            "return 32>>2",
            "return 1<2",
            "return 2.5<=2.5",
            "return 1==1.0",
            "return 0/0 ~= 0/0",
            "return (0/0) < 1",
            "return 3>2",
            "return 3>=3",
            "return not nil",
            "return not false",
            "return not 0",
            "local x=0 if 1<2 then x=3 else x=4 end return x",
            "local i=0 while i<10 do i=i+1 end return i",
            "local function f(a,b) return a+b end return f(2,3)",
            "local function f() return 7 end return f()",
            "local function f(self,n) if n==0 then return n end return self(self,n-1) end return f(f,2000)",
            ("local function g() local function f() return 2,3 end return 1,f() end "
             "local a,b,c = g() return a + 10*b + 100*c"),
            "local function f(a,b) return a+b, a*b end local x,y=f(3,4) return y",
            "local function f(x) return x*2 end return f(4)+1",
            "local function f() return 1 end return f() + 2",
        };
        for (const char* source : corpus) compare_with_vm(source);
    } else {
        std::printf("native_test: W^X execution unsupported on this host, skipping corpus\n");
    }
    check_relocatable_object();

    if (failures != 0) {
        std::fprintf(stderr, "native tests: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("native tests passed\n");
    return 0;
}
