// lua_runtime.h — Lua runtime implementation using sol2
#ifndef DOMHTTP_LUA_RUNTIME_H
#define DOMHTTP_LUA_RUNTIME_H

#include "domhttp/runtime.h"
#include <unordered_map>
#include <string>

namespace domhttp {

class TemplateEngine;

class LuaRuntime : public Runtime {
public:
    LuaRuntime();
    ~LuaRuntime() override;

    std::string name() const override { return "lua"; }
    bool load_program(std::string_view name, std::string_view source) override;
    std::optional<Response> execute(std::string_view name, const Request& req) override;
    bool has_program(std::string_view name) const override;
    void set_template_engine(TemplateEngine* engine);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domhttp

#endif
