#include "projection.hpp"
#include CEPHYR_PROFILE_HEADER
#include <string_view>
#include <string>
#include <vector>
#include <unordered_map>
#include <stdexcept>
#include <bit>

using Word = int64_t;
namespace {
struct BindingLibrary {
#ifdef CEPHYR_LAZY_PROFILE
    std::shared_ptr<Module> image;
    void load(const Tools &tools) {
        if (image) return;
        static constexpr char source[] =
#include "embedded.inc"
        ;
        Temp temp;
        const auto input = temp.path / "profile.i";
        const auto output = temp.path / "profile.so";
        write(input, source);
        tool({tools.cc, "-std=c11", "-O2", "-fPIC", "-shared", "-Wl,-z,defs",
              input.string(), "-o", output.string()}, temp.path / "diagnostics",
             timeout_seconds(tools.timeout));
        auto loaded = std::make_shared<Module>();
        loaded->handle = dlopen(output.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!loaded->handle) throw std::runtime_error(dlerror());
        image = std::move(loaded);
    }
    template<class T> T lookup(const char *symbol) const {
        dlerror();
        auto address = dlsym(image->handle, symbol);
        if (const char *error = dlerror()) throw std::runtime_error(error);
        if (!address) throw std::runtime_error("null profile symbol");
        return reinterpret_cast<T>(address);
    }
#define BIND_SYMBOL(lib, symbol) lib.lookup<decltype(&::symbol)>(#symbol)
#else
#define BIND_SYMBOL(lib, symbol) (&::symbol)
#endif
};

struct Object {
    std::string type;
    explicit Object(const char *name) : type(name) {}
    virtual ~Object() = default;
    virtual Word apply(std::string_view, Word, Word) = 0;
    static void require(int ok) { if (!ok) throw std::bad_alloc(); }
    static void found(int ok) {
        if (!ok) throw std::out_of_range("empty container or missing key");
    }
};

template<class T> std::unique_ptr<Object> make_object(const BindingLibrary &lib) {
    return std::make_unique<T>(lib);
}

#include "adapters.inc"
#undef BIND_SYMBOL
} // namespace

struct cephyr_module {
    std::string type;
    std::vector<cephyr_operation> ops;
#if defined(__linux__) && defined(__x86_64__)
    std::shared_ptr<Module> native;
#endif
    void add(const char *name, unsigned argc, unsigned result = CEPHYR_VOID) {
        cephyr_operation op{name, argc, result, {}};
        for (unsigned i = 0; i < argc; ++i)
            op.args[i] = i == 0 && !type.empty() ? CEPHYR_HANDLE : CEPHYR_I64;
        ops.push_back(op);
    }
    std::unique_ptr<Object> (*factory)(const BindingLibrary &) = nullptr;
    void builtin(std::string kind) {
        type = std::move(kind);
#include "registry.inc"
        throw std::invalid_argument("unknown Millstone runtime adapter");
    }
};

struct cephyr_runtime {
    unsigned flags;
    char error[4096]{};
    std::unordered_map<std::string, std::unique_ptr<cephyr_module>> modules;
    // Keep the loaded code alive through the last adapter destructor.
    BindingLibrary library;
    std::unordered_map<Word, std::unique_ptr<Object>> objects;
#if defined(__linux__) && defined(__x86_64__)
    Tools tools{"", "cephyr", "cc", ""};
    std::vector<Root> configured;
#endif
    template<class F> int protect(F fn) noexcept {
        error[0] = 0;
        try { fn(); return 0; }
        catch (const std::exception &e) { std::snprintf(error, sizeof error, "%s", e.what()); }
        catch (...) { std::snprintf(error, sizeof error, "runtime failure"); }
        return -1;
    }
    Word invoke(const cephyr_module &m, size_t index, const cephyr_value *a) {
        const auto &op = m.ops.at(index);
#if defined(__linux__) && defined(__x86_64__)
        if (m.native) {
            const auto &f = m.native->functions.at(index);
            std::array<Word, arity_limit> words{};
            for (size_t i = 0; i < f.args.size(); ++i) {
                words[i] = a[i].value;
                range(words[i], f, i);
            }
            Word result{};
            int status = f.call(words.data(), &result);
            if (status > 0) throw range_error(f, status - 1);
            if (status < 0) throw std::range_error("kernel " + f.name + " result exceeds signed integer range");
            return result;
        }
#endif
        std::string_view name(op.name);
        if (name == "New") {
            static std::atomic<uint64_t> next{1};
            auto id = next.fetch_add(1);
            if (id > INT64_MAX) throw std::overflow_error("handle limit");
            objects.emplace(id, m.factory(library));
            return id;
        }
        auto it = objects.find(a[0].value);
        if (it == objects.end() || it->second->type != m.type)
            throw std::invalid_argument("invalid or expired kernel handle");
        if (name == "Destroy") { objects.erase(it); return 0; }
        return it->second->apply(name, op.argc > 1 ? a[1].value : 0, op.argc > 2 ? a[2].value : 0);
    }
};

unsigned cephyr_rt_version() { return CEPHYR_RUNTIME_ABI; }
cephyr_runtime *cephyr_rt_open(unsigned flags) {
    if (flags & ~(CEPHYR_RT_NATIVE | CEPHYR_RT_CHECK)) return nullptr;
    try {
        auto rt = std::make_unique<cephyr_runtime>();
        rt->flags = flags;
        return rt.release();
    } catch (...) { return nullptr; }
}
int cephyr_rt_configure(cephyr_runtime *rt, const char *path, const char *driver,
                        const char *cc, const char *timeout) {
    if (!rt) return -1;
    return rt->protect([&] {
        if (!rt->modules.empty()) throw std::logic_error("runtime already in use");
#if defined(__linux__) && defined(__x86_64__)
        rt->tools = Tools{path ? path : "", driver && *driver ? driver : "cephyr",
                          cc && *cc ? cc : "cc", timeout ? timeout : ""};
        rt->configured.clear();
#else
        (void)path; (void)driver; (void)cc; (void)timeout;
#endif
    });
}
void cephyr_rt_close(cephyr_runtime *rt) { delete rt; }
const char *cephyr_rt_error(const cephyr_runtime *rt) { return rt ? rt->error : "null runtime"; }
size_t cephyr_rt_count(const cephyr_module *m) { return m ? m->ops.size() : 0; }
const cephyr_operation *cephyr_rt_operation(const cephyr_module *m, size_t i) {
    return i < cephyr_rt_count(m) ? &m->ops[i] : nullptr;
}
int cephyr_rt_import(cephyr_runtime *rt, const char *path, const cephyr_module **out) {
    if (!rt) return -1;
    return rt->protect([&] {
        if (!path || !out) throw std::invalid_argument("missing module name or output");
        std::string key(path);
        if (auto it = rt->modules.find(key); it != rt->modules.end()) {
            *out = it->second.get();
            return;
        }
        if (rt->modules.size() >= 64) throw std::length_error("too many kernel imports");
        auto m = std::make_unique<cephyr_module>();
        constexpr std::string_view prefix = "kernels.millstone.";
        if (key.starts_with(prefix)) {
            m->builtin(key.substr(prefix.size()));
#ifdef CEPHYR_LAZY_PROFILE
            if (!(rt->flags & CEPHYR_RT_CHECK)) {
                if (!(rt->flags & CEPHYR_RT_NATIVE))
                    throw std::runtime_error("runtime profile requires native execution permission");
                rt->library.load(rt->tools);
            }
#endif
        }
        else {
#if defined(__linux__) && defined(__x86_64__)
            if (!(rt->flags & CEPHYR_RT_NATIVE)) throw std::runtime_error("native imports disabled");
            if (rt->configured.empty()) rt->configured = roots(rt->tools.path);
            m->native = import(resolve(key, rt->configured), rt->flags & CEPHYR_RT_CHECK, rt->tools);
            for (const auto &f : m->native->functions)
                m->add(f.name.c_str(), f.args.size(), f.result.c == "void" ? CEPHYR_VOID : CEPHYR_I64);
#else
            throw std::runtime_error("native imports require Linux x86-64");
#endif
        }
        *out = rt->modules.emplace(key, std::move(m)).first->second.get();
    });
}
int cephyr_rt_call(cephyr_runtime *rt, const cephyr_module *m, size_t index,
                   const cephyr_value *a, size_t argc, cephyr_value *result) {
    if (!rt) return -1;
    return rt->protect([&] {
        if (rt->flags & CEPHYR_RT_CHECK) throw std::logic_error("check-only runtime");
        bool owned = false;
        for (const auto &entry : rt->modules) if (entry.second.get() == m) owned = true;
        if (!owned || !result || (argc && !a)) throw std::invalid_argument("invalid kernel call");
        const auto &op = m->ops.at(index);
        if (argc != op.argc) throw std::invalid_argument("kernel argument count mismatch");
        for (size_t i = 0; i < argc; ++i)
            if (op.args[i] != a[i].kind) throw std::invalid_argument("kernel argument kind mismatch");
        *result = {op.result, rt->invoke(*m, index, a)};
    });
}
