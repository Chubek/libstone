#include "projection.hpp"
#include "mulib-vec.h"
#include "mulib-stack.h"
#include "mulib-queue.h"
#include "mulib-deque.h"
#include "mulib-map.h"
#include "mulib-set.h"
#include "mulib-avl.h"
#include "mulib-arena.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <stdexcept>
#include <bit>

using Word = int64_t;
struct Object {
    std::string type;
    mulib_vec_t vec{};
    mulib_stack_t *stack{};
    mulib_queue_t queue{};
    mulib_deque_t deque{};
    mulib_map_t map{};
    mulib_set_t set{};
    mulib_avl_t avl{};
    mulib_arena_t arena{};
    std::vector<Word *> cells;

    explicit Object(const std::string &name) : type(name) {
        mulib_vec_init(&vec, sizeof(Word));
        mulib_queue_init(&queue, sizeof(Word));
        mulib_deque_init(&deque, sizeof(Word));
        mulib_map_init(&map);
        mulib_set_init(&set);
        mulib_avl_init(&avl);
        mulib_arena_init(&arena, 4096);
        if (type == "stack") {
            stack = mulib_stack_create();
            if (!stack) throw std::bad_alloc();
            mulib_stack_set_stride(stack, sizeof(Word));
        }
    }
    ~Object() {
        mulib_vec_free(&vec);
        if (stack) mulib_stack_destroy(stack);
        mulib_queue_free(&queue);
        mulib_deque_free(&deque);
        for (size_t i = 0; i < map.length; ++i)
            delete static_cast<Word *>(map.items[i].value);
        mulib_map_free(&map);
        mulib_set_free(&set);
        mulib_avl_free(&avl);
        mulib_arena_reset(&arena);
    }
    Object(const Object &) = delete;
    Object &operator=(const Object &) = delete;

    Word apply(std::string_view op, Word x, Word y) {
        auto require = [](int ok) { if (!ok) throw std::bad_alloc(); };
        auto found = [](int ok) { if (!ok) throw std::out_of_range("empty container or missing key"); };
        Word out = 0;
        if (type == "vec") {
            if (op == "Size") return vec.length;
            if (op == "Push") require(mulib_vec_push(&vec, &x));
            else if (op == "Pop") found(mulib_vec_pop(&vec, &out));
            else {
                auto *slot = static_cast<Word *>(mulib_vec_at(&vec, x));
                if (!slot) throw std::out_of_range("invalid vector index");
                if (op == "Set") *slot = y;
                else return *slot;
            }
        } else if (type == "stack") {
            if (op == "Size") return stack->length;
            if (op == "Push") require(mulib_stack_push(stack, &x));
            else found(mulib_stack_pop(stack, &out));
        } else if (type == "queue") {
            if (op == "Size") return queue.length;
            if (op == "Push") require(mulib_queue_push(&queue, &x));
            else found(mulib_queue_pop(&queue, &out));
        } else if (type == "deque") {
            if (op == "Size") return deque.length;
            if (op == "PushFront") require(mulib_deque_push_front(&deque, &x));
            else if (op == "PushBack") require(mulib_deque_push_back(&deque, &x));
            else if (op == "PopFront") found(mulib_deque_pop_front(&deque, &out));
            else found(mulib_deque_pop_back(&deque, &out));
        } else if (type == "set") {
            if (op == "Size") return set.length;
            if (op == "Contains") return mulib_set_contains(&set, x);
            if (op == "Remove") return mulib_set_remove(&set, x);
            require(mulib_set_add(&set, x));
        } else if (type == "map") {
            if (op == "Size") return map.length;
            auto key = std::to_string(x);
            void *ptr = nullptr;
            int exists = mulib_map_get(&map, key.c_str(), &ptr);
            auto *slot = static_cast<Word *>(ptr);
            if (op == "Remove") {
                if (!exists) return 0;
                mulib_map_remove(&map, key.c_str());
                delete slot;
                return 1;
            }
            if (op == "Get") { found(exists); return *slot; }
            if (exists) *slot = y;
            else {
                auto cell = std::make_unique<Word>(y);
                require(mulib_map_set(&map, key.c_str(), cell.get()));
                cell.release();
            }
        } else if (type == "avl") {
            if (op == "Size") return avl.size;
            if (op == "Remove") return mulib_avl_remove(&avl, x, nullptr);
            if (op == "Get") {
                uint64_t bits;
                found(mulib_avl_get(&avl, x, &bits));
                return std::bit_cast<Word>(bits);
            }
            require(mulib_avl_set(&avl, x, std::bit_cast<uint64_t>(y)));
        } else {
            if (op == "Size") return cells.size();
            if (op == "Reset") {
                cells.clear();
                mulib_arena_reset(&arena);
            } else if (op == "Alloc") {
                auto *cell = static_cast<Word *>(mulib_arena_alloc(&arena, sizeof(Word)));
                require(cell != nullptr);
                *cell = x;
                cells.push_back(cell);
                return cells.size() - 1;
            } else if (op == "Set") *cells.at(x) = y;
            else return *cells.at(x);
        }
        return out;
    }
};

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
    void builtin(std::string kind) {
        type = std::move(kind);
        add("New", 0, CEPHYR_HANDLE);
        add("Destroy", 1);
        add("Size", 1, CEPHYR_I64);
        if (type == "vec" || type == "stack" || type == "queue") {
            add("Push", 2);
            add("Pop", 1, CEPHYR_I64);
        }
        if (type == "deque") {
            add("PushFront", 2); add("PushBack", 2);
            add("PopFront", 1, CEPHYR_I64); add("PopBack", 1, CEPHYR_I64);
        } else if (type == "set") {
            add("Add", 2); add("Contains", 2, CEPHYR_I64);
        } else if (type == "arena") {
            add("Alloc", 2, CEPHYR_I64); add("Reset", 1);
        } else if (type != "vec" && type != "stack" && type != "queue" &&
                   type != "map" && type != "avl") {
            throw std::invalid_argument("unknown Millstone runtime adapter");
        }
        if (type == "set" || type == "map" || type == "avl") add("Remove", 2, CEPHYR_I64);
        if (type == "vec" || type == "map" || type == "avl" || type == "arena") {
            add("Get", 2, CEPHYR_I64); add("Set", 3);
        }
    }
};

struct cephyr_runtime {
    unsigned flags;
    char error[4096]{};
    std::unordered_map<std::string, std::unique_ptr<cephyr_module>> modules;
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
            objects.emplace(id, std::make_unique<Object>(m.type));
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
        if (key.starts_with(prefix)) m->builtin(key.substr(prefix.size()));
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
