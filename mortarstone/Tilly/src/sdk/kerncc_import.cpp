#include "kerncc_import.hpp"
#include "kerncc_config.hpp"
#include <ccamr/state.hpp>
#include <kerncc/catalog.hpp>
#include <kernir/backend.hpp>
#include <dynidl/integer.hpp>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <unistd.h>

namespace tilly_kerncc {
namespace {
namespace fs = std::filesystem;
namespace kcc = millstone::kerncc;
namespace kir = am8::kernir;
namespace dyn = tourchstone::dynidl;
using ccamr::Value;
using Args = std::span<const Value>;

std::string setting(const char* key, const char* fallback) {
    const char* value = std::getenv(key);
    return value && *value ? value : fallback;
}
std::string string_arg(Args a, std::size_t i) {
    if (i >= a.size() || !a[i].as_string()) throw kir::Error("expected kernel string argument");
    return *a[i].as_string();
}
std::vector<std::string> split_paths(std::string_view value) {
    std::vector<std::string> out;
    while (!value.empty()) {
        auto n = value.find(':');
        auto part = value.substr(0, n);
        if (!part.empty()) out.emplace_back(part);
        if (n == value.npos) break;
        value.remove_prefix(n + 1);
    }
    return out;
}
std::string catalog_name(std::string_view path) {
    constexpr std::string_view prefix = "kernels.millstone.";
    if (!path.starts_with(prefix)) throw kir::Error("KernCC import must start with kernels.millstone.");
    path.remove_prefix(prefix.size());
    if (path.empty() || path.size() >= 256 || path.starts_with('.') || path.ends_with('.') ||
        path.find("..") != path.npos || path.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-+.") != path.npos)
        throw kir::Error("invalid KernCC catalog name");
    return std::string(path);
}
struct Workspace {
    fs::path path;
    Workspace() {
        auto pattern = (fs::temp_directory_path() / "tilly-kerncc-XXXXXX").string();
        std::vector<char> chars(pattern.begin(), pattern.end()); chars.push_back(0);
        const char* result = ::mkdtemp(chars.data());
        if (!result) throw kir::Error("cannot create private KernCC workspace");
        path = result;
    }
    ~Workspace() { std::error_code ec; fs::remove_all(path, ec); }
};
struct Kernel {
    kir::Module module;
    std::map<std::string, dyn::IntegerSignature> signatures;
    std::optional<dyn::Library> library;
    std::map<std::string, dyn::IntegerFunction> functions;
    std::string exports() const {
        std::string list;
        for (const auto& [name, sig] : signatures)
            list += name + ":" + std::to_string(sig.arguments.size()) + ",";
        return list;
    }
};
}
struct Session::Impl {
    inline static thread_local Impl* active = nullptr;
    Impl* previous = nullptr;
    ccamr::State& state;
    bool check_only;
    std::optional<Workspace> workspace; // destroyed after the loaded libraries
    std::optional<kcc::Catalog> catalog;
    std::map<std::string, Kernel> modules;
    std::map<std::string, Kernel*> aliases;
    explicit Impl(ccamr::State& s, bool check) : state(s), check_only(check) {}
    static Impl& current(ccamr::State& s) {
        if (!active || &active->state != &s) throw kir::Error("no active KernCC session");
        return *active;
    }
    Kernel& import(const std::string& name) {
        if (auto i = modules.find(name); i != modules.end()) return i->second;
        if (setting("TILLY_ALLOW_NATIVE_KERNELS", "0") != "1")
            throw kir::Error("KernCC imports require TILLY_ALLOW_NATIVE_KERNELS=1 (trusted C code only)");
        if (!catalog) catalog.emplace(kcc::Catalog::read(setting("TILLY_KERNCC_CATALOG", TILLY_KERNCC_DEFAULT_CATALOG)));
        auto parameters = kcc::Parameters::ever_lasting();
        parameters.includes = split_paths(setting("TILLY_KERNCC_INCLUDE_PATH", TILLY_KERNCC_DEFAULT_INCLUDES));
        Kernel k;
        k.module = catalog->compile(name, parameters);
        // Project only defined, fixed-prototype integer functions. The full
        // checked AST and dependencies are retained for the KernIR backend.
        auto& m = k.module;
        std::erase_if(m.exports, [&](const kir::Export& e) {
            kir::Json f = e;
            f["return_type"] = m.nodes.at(e.node).type;
            auto sig = dyn::integer_signature(f, m.target);
            if (!sig) return true;
            k.signatures.emplace(e.name, std::move(*sig));
            return false;
        });
        if (k.signatures.empty()) throw kir::Error("kernel has no supported integer exports: " + name);
        if (k.signatures.size() > 256) throw kir::Error("kernel export limit exceeded: " + name);
        kir::verify(m);
        return modules.emplace(name, std::move(k)).first->second;
    }
    void build(Kernel& k) {
        if (k.library) return;
        if (check_only) throw kir::Error("native KernCC calls are disabled in check/inspect mode");
        if (!workspace) workspace.emplace();
        // Kernel names are catalog identifiers, not filesystem paths. Use a
        // numeric name rather than incorporating user input into output paths.
        // Use the count of built modules to avoid clashes with loaded libraries.
        std::size_t built = 0;
        for (const auto& [name, module] : modules) if (module.library) ++built;
        auto path = workspace->path / ("module-" + std::to_string(built) + ".so");
        kir::BackendRequest request;
        request.trusted_native = true;
        request.optimization = k.module.options.value("native_optimization", 0u);
        request.compiler = setting("TILLY_KERNIR_CC", TILLY_KERNIR_DEFAULT_CC);
        request.neotmg = setting("TILLY_KERNIR_NEOTMG", TILLY_KERNIR_DEFAULT_NEOTMG);
        for (auto& lib : split_paths(setting("TILLY_KERNIR_LIBRARIES", ""))) {
            if (lib.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_+-.") != lib.npos || lib.starts_with('-'))
                throw kir::Error("invalid KernIR link library name");
            request.link_arguments.push_back("-l" + lib);
        }
        kir::native_build(k.module, path, "shared", request);
        auto library = dyn::Library::load(path, true);
        std::map<std::string, dyn::IntegerFunction> functions;
        for (const auto& [name, sig] : k.signatures)
            functions.emplace(name, dyn::IntegerFunction(library, name, sig));
        k.library.emplace(std::move(library));
        k.functions = std::move(functions);
    }
    static Value load(ccamr::State& s, Args args, ccamr::Span) {
        auto& self = current(s);
        if (args.size() != 2) throw kir::Error("expected kernel alias and catalog name");
        auto alias = string_arg(args, 0);
        if (!kir::identifier(alias) || self.aliases.contains(alias) || self.aliases.size() >= 64)
            throw kir::Error("invalid, duplicate, or excessive kernel imports");
        auto name = catalog_name(string_arg(args, 1));
        auto& kernel = self.import(name);
        self.aliases.emplace(alias, &kernel);
        return Value(kernel.exports());
    }
    static Value call(ccamr::State& s, Args args, ccamr::Span) {
        auto& self = current(s);
        auto alias = self.aliases.find(string_arg(args, 0));
        if (alias == self.aliases.end()) throw kir::Error("unknown kernel alias");
        auto& kernel = *alias->second;
        auto name = string_arg(args, 1);
        auto sig = kernel.signatures.find(name);
        if (sig == kernel.signatures.end()) throw kir::Error("kernel function is not exported");
        if (args.size() != sig->second.arguments.size() + 2) throw kir::Error("kernel argument count mismatch");
        std::vector<std::int64_t> values;
        for (const auto& arg : args.subspan(2)) {
            auto i = arg.as_integer();
            if (!i) throw kir::Error("expected integer kernel argument");
            values.push_back(*i);
        }
        self.build(kernel);
        auto result = kernel.functions.at(name)(values);
        return result ? Value(*result) : Value();
    }
};
Session::Session(ccamr::State& s, bool check_only) : impl_(std::make_unique<Impl>(s, check_only)) {
    if (!s.register_function("tilly_kerncc_import", Impl::load)) throw kir::Error("cannot register KernCC import callback");
    if (!s.register_function("tilly_kerncc_call", Impl::call)) {
        s.libraries().remove("tilly_kerncc_import");
        throw kir::Error("cannot register KernCC call callback");
    }
    impl_->previous = std::exchange(Impl::active, impl_.get());
}
Session::~Session() {
    impl_->state.libraries().remove("tilly_kerncc_call");
    impl_->state.libraries().remove("tilly_kerncc_import");
    Impl::active = impl_->previous;
}
}
