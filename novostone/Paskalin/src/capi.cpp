#include "internal.hpp"
#include "paskalin.h"
#include <cstring>
struct pask_program {
    pask::Program impl;
};
namespace {
thread_local char message[2048];
template <typename T, typename F> T *protect(F f) noexcept {
    message[0] = 0;
    try {
        return f();
    } catch (const std::exception &e) {
        std::snprintf(message, sizeof message, "%s", e.what());
    } catch (...) {
        std::snprintf(message, sizeof message, "unknown C++ exception");
    }
    return nullptr;
}
} // namespace
extern "C" {
pask_program *pask_load(const void *bytes, size_t size) {
    return protect<pask_program>([&] {
        pask::require(bytes && size, "missing program");
        auto p = pask::Program::load(std::string(static_cast<const char *>(bytes), size));
        p.verify();
        return new pask_program{std::move(p)};
    });
}
void pask_free(pask_program *p) {
    delete p;
}
const char *pask_error(void) {
    return message;
}
char *pask_run(const pask_program *p, const char *graph, const char *inputs, size_t workers) {
    return protect<char>([&] {
        pask::require(p, "missing program");
        auto a = pask::Value::parse(inputs ? inputs : "{}");
        pask::Options o;
        o.workers = workers;
        auto v = pask::Value(p->impl.run(graph ? graph : "", a.fields(), o)).show();
        char *r = new char[v.size() + 1];
        std::memcpy(r, v.c_str(), v.size() + 1);
        return r;
    });
}
void pask_release(char *p) {
    delete[] p;
}
}
