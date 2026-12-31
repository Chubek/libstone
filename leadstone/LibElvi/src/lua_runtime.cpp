// lua_runtime.cpp — Lua runtime using the Lua C API
#include "domhttp/lua_runtime.h"
#include "domhttp/template.h"

extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <cctype>
#include <mutex>
#include <unordered_map>

namespace domhttp {

namespace {

using Json = nlohmann::json;

struct LuaProgram {
    int handle_ref = LUA_NOREF;
};

bool is_valid_http_status(int status) {
    return status >= 100 && status <= 599;
}

bool is_valid_header_name(std::string_view name) {
    if (name.empty()) return false;
    for (const unsigned char character : name) {
        if (std::isalnum(character) || character == '!' || character == '#' ||
            character == '$' || character == '%' || character == '&' ||
            character == '\'' || character == '*' || character == '+' ||
            character == '-' || character == '.' || character == '^' ||
            character == '_' || character == '`' || character == '|' ||
            character == '~') {
            continue;
        }
        return false;
    }
    return true;
}

bool is_valid_header_value(std::string_view value) {
    for (const unsigned char character : value) {
        if (character == '\t' || character >= 0x20) continue;
        return false;
    }
    return true;
}

bool has_content_type_header(const Response& response) {
    constexpr std::string_view expected = "Content-Type";
    for (const auto& [name, _] : response.headers) {
        if (name.size() != expected.size()) continue;
        bool equal = true;
        for (size_t index = 0; index < name.size(); ++index) {
            if (std::tolower(static_cast<unsigned char>(name[index])) !=
                std::tolower(static_cast<unsigned char>(expected[index]))) {
                equal = false;
                break;
            }
        }
        if (equal) return true;
    }
    return false;
}

static std::unordered_map<std::string, std::string> lua_context_to_map(lua_State* L, int index) {
    std::unordered_map<std::string, std::string> result;
    if (!lua_istable(L, index)) return result;
    index = lua_absindex(L, index);
    lua_pushnil(L);
    while (lua_next(L, index) != 0) {
        const char* key = lua_tostring(L, -2);
        if (key) {
            size_t length = 0;
            const char* value = luaL_tolstring(L, -1, &length);
            result.emplace(key, std::string(value ? value : "", length));
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    return result;
}

static Json lua_to_json(lua_State* L, int index);

static void json_to_lua(lua_State* L, const Json& value) {
    if (value.is_null()) {
        lua_pushnil(L);
    } else if (value.is_boolean()) {
        lua_pushboolean(L, value.get<bool>());
    } else if (value.is_number_integer()) {
        lua_pushinteger(L, static_cast<lua_Integer>(value.get<long long>()));
    } else if (value.is_number_float()) {
        lua_pushnumber(L, static_cast<lua_Number>(value.get<double>()));
    } else if (value.is_string()) {
        lua_pushlstring(L, value.get_ref<const std::string&>().c_str(), value.get_ref<const std::string&>().size());
    } else if (value.is_array()) {
        lua_createtable(L, static_cast<int>(value.size()), 0);
        int i = 1;
        for (const auto& item : value) {
            json_to_lua(L, item);
            lua_rawseti(L, -2, i++);
        }
    } else if (value.is_object()) {
        lua_createtable(L, 0, static_cast<int>(value.size()));
        for (const auto& [key, item] : value.items()) {
            json_to_lua(L, item);
            lua_setfield(L, -2, key.c_str());
        }
    } else {
        lua_pushnil(L);
    }
}

static Json lua_array_to_json(lua_State* L, int index, int count) {
    Json arr = Json::array();
    index = lua_absindex(L, index);
    for (int i = 1; i <= count; ++i) {
        lua_rawgeti(L, index, i);
        arr.push_back(lua_to_json(L, -1));
        lua_pop(L, 1);
    }
    return arr;
}

static Json lua_object_to_json(lua_State* L, int index) {
    Json obj = Json::object();
    lua_pushnil(L);
    while (lua_next(L, index) != 0) {
        std::string key = lua_tostring(L, -2) ? lua_tostring(L, -2) : "";
        obj[key] = lua_to_json(L, -1);
        lua_pop(L, 1);
    }
    return obj;
}

static bool is_sequential_array(lua_State* L, int index, int& count) {
    index = lua_absindex(L, index);
    int max_index = 0;
    count = 0;
    bool array_like = true;
    lua_pushnil(L);
    while (lua_next(L, index) != 0) {
        if (!lua_isinteger(L, -2)) {
            array_like = false;
        } else {
            lua_Integer k = lua_tointeger(L, -2);
            if (k <= 0) {
                array_like = false;
            } else {
                max_index = std::max(max_index, static_cast<int>(k));
                ++count;
            }
        }
        lua_pop(L, 1);
    }
    return array_like && max_index == count;
}

static Json lua_to_json(lua_State* L, int index) {
    index = lua_absindex(L, index);
    switch (lua_type(L, index)) {
    case LUA_TNIL:
        return nullptr;
    case LUA_TBOOLEAN:
        return static_cast<bool>(lua_toboolean(L, index));
    case LUA_TNUMBER:
        if (lua_isinteger(L, index)) {
            return static_cast<long long>(lua_tointeger(L, index));
        }
        return static_cast<double>(lua_tonumber(L, index));
    case LUA_TSTRING: {
        size_t len = 0;
        const char* s = lua_tolstring(L, index, &len);
        return std::string(s ? s : "", len);
    }
    case LUA_TTABLE: {
        int count = 0;
        if (is_sequential_array(L, index, count)) {
            return lua_array_to_json(L, index, count);
        }
        return lua_object_to_json(L, index);
    }
    default:
        return nullptr;
    }
}

static int lua_json_encode(lua_State* L) {
    if (!lua_istable(L, 1)) {
        return luaL_error(L, "json.encode expects a table");
    }
    Json value = lua_to_json(L, 1);
    auto dumped = value.dump();
    lua_pushlstring(L, dumped.c_str(), dumped.size());
    return 1;
}

static int lua_json_decode(lua_State* L) {
    const char* input = luaL_checkstring(L, 1);
    try {
        Json value = Json::parse(input);
        json_to_lua(L, value);
        return 1;
    } catch (const std::exception& e) {
        return luaL_error(L, "json.decode failed: %s", e.what());
    }
}

static void register_json(lua_State* L) {
    lua_newtable(L);
    lua_pushcfunction(L, lua_json_encode);
    lua_setfield(L, -2, "encode");
    lua_pushcfunction(L, lua_json_decode);
    lua_setfield(L, -2, "decode");
    lua_setglobal(L, "json");
}

static int lua_template_render(lua_State* L) {
    auto* engine = static_cast<TemplateEngine*>(lua_touserdata(L, lua_upvalueindex(1)));
    const char* name = luaL_checkstring(L, 1);
    if (!engine) return luaL_error(L, "template engine unavailable");
    const auto context = lua_context_to_map(L, 2);
    const auto rendered = engine->render(name, context);
    lua_pushlstring(L, rendered.data(), rendered.size());
    return 1;
}

static int lua_template_render_string(lua_State* L) {
    auto* engine = static_cast<TemplateEngine*>(lua_touserdata(L, lua_upvalueindex(1)));
    size_t source_length = 0;
    const char* source = luaL_checklstring(L, 1, &source_length);
    if (!engine) return luaL_error(L, "template engine unavailable");
    const auto context = lua_context_to_map(L, 2);
    const auto rendered = engine->render_string(std::string_view(source, source_length), context);
    lua_pushlstring(L, rendered.data(), rendered.size());
    return 1;
}

static void register_template(lua_State* L, TemplateEngine* engine) {
    lua_newtable(L);
    lua_pushlightuserdata(L, engine);
    lua_pushcclosure(L, lua_template_render, 1);
    lua_setfield(L, -2, "render");
    lua_pushlightuserdata(L, engine);
    lua_pushcclosure(L, lua_template_render_string, 1);
    lua_setfield(L, -2, "render_string");
    lua_setglobal(L, "template");
}

static void open_required_libraries(lua_State* L) {
    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_LOADLIBNAME, luaopen_package, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_pop(L, 1);
    lua_pushnil(L);
    lua_setglobal(L, "io");
    lua_pushnil(L);
    lua_setglobal(L, "os");
    lua_pushnil(L);
    lua_setglobal(L, "debug");

    // Keep package metadata available for compatibility, but disable every
    // operation that can load arbitrary native code or read from the host
    // filesystem.
    lua_getglobal(L, LUA_LOADLIBNAME);
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        lua_setfield(L, -2, "loadlib");
        lua_pushliteral(L, "");
        lua_setfield(L, -2, "path");
        lua_pushliteral(L, "");
        lua_setfield(L, -2, "cpath");
        lua_pushnil(L);
        lua_setfield(L, -2, "searchers");
        lua_pushnil(L);
        lua_setfield(L, -2, "loaders");
    }
    lua_pop(L, 1);

    lua_pushnil(L);
    lua_setglobal(L, "dofile");
    lua_pushnil(L);
    lua_setglobal(L, "loadfile");
    lua_pushnil(L);
    lua_setglobal(L, "load");
}

static void copy_request_to_lua(lua_State* L, const Request& req) {
    lua_newtable(L);
    lua_pushlstring(L, req.method.c_str(), req.method.size());
    lua_setfield(L, -2, "method");
    lua_pushlstring(L, req.path.c_str(), req.path.size());
    lua_setfield(L, -2, "path");
    lua_pushlstring(L, req.body.c_str(), req.body.size());
    lua_setfield(L, -2, "body");
    lua_pushinteger(L, static_cast<lua_Integer>(req.remote_port));
    lua_setfield(L, -2, "remote_port");
    lua_pushlstring(L, req.remote_addr.c_str(), req.remote_addr.size());
    lua_setfield(L, -2, "remote_addr");

    lua_newtable(L);
    for (const auto& [key, value] : req.headers) {
        lua_pushlstring(L, value.c_str(), value.size());
        lua_setfield(L, -2, key.c_str());
    }
    lua_setfield(L, -2, "headers");

    lua_newtable(L);
    for (const auto& [key, value] : req.query_params) {
        lua_pushlstring(L, value.c_str(), value.size());
        lua_setfield(L, -2, key.c_str());
    }
    lua_setfield(L, -2, "query");

    lua_newtable(L);
    for (const auto& [key, value] : req.route_params) {
        lua_pushlstring(L, value.c_str(), value.size());
        lua_setfield(L, -2, key.c_str());
    }
    lua_setfield(L, -2, "params");
}

static std::optional<Response> response_from_lua(lua_State* L, int index) {
    if (!lua_istable(L, index)) {
        return Response::error(500, "Lua handler must return a table");
    }

    index = lua_absindex(L, index);
    Response res;

    lua_getfield(L, index, "status");
    if (!lua_isnil(L, -1)) {
        if (!lua_isinteger(L, -1)) {
            lua_pop(L, 1);
            return Response::error(500, "Lua response status must be an integer");
        }
        const auto status_value = lua_tointeger(L, -1);
        if (status_value < 100 || status_value > 599) {
            lua_pop(L, 1);
            return Response::error(500, "Lua response status is invalid");
        }
        const auto status = static_cast<int>(status_value);
        if (!is_valid_http_status(status)) {
            lua_pop(L, 1);
            return Response::error(500, "Lua response status is invalid");
        }
        res.status = status;
    }
    lua_pop(L, 1);

    lua_getfield(L, index, "body");
    if (lua_isstring(L, -1)) {
        size_t len = 0;
        const char* s = lua_tolstring(L, -1, &len);
        res.body.assign(s ? s : "", len);
    }
    lua_pop(L, 1);

    lua_getfield(L, index, "headers");
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2) != 0) {
            size_t key_length = 0;
            size_t value_length = 0;
            const char* key = lua_tolstring(L, -2, &key_length);
            const char* value = lua_tolstring(L, -1, &value_length);
            if (key && value && is_valid_header_name(std::string_view(key, key_length)) &&
                is_valid_header_value(std::string_view(value, value_length))) {
                res.headers[std::string(key, key_length)] =
                    std::string(value, value_length);
            } else {
                spdlog::warn("Ignoring invalid header returned by Lua program");
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    if (!has_content_type_header(res)) {
        res.headers["Content-Type"] = "text/plain; charset=utf-8";
    }
    return res;
}

} // namespace

struct LuaRuntime::Impl {
    lua_State* L = nullptr;
    std::unordered_map<std::string, LuaProgram> programs;
    mutable std::mutex mutex;

    Impl() : L(luaL_newstate()) {
        if (L) {
            open_required_libraries(L);
            register_json(L);
        }
    }

    ~Impl() {
        if (!L) {
            return;
        }
        for (auto& [_, program] : programs) {
            if (program.handle_ref != LUA_NOREF) {
                luaL_unref(L, LUA_REGISTRYINDEX, program.handle_ref);
            }
        }
        lua_close(L);
    }
};

LuaRuntime::LuaRuntime() : impl_(std::make_unique<Impl>()) {
    if (!impl_->L) {
        spdlog::error("Failed to initialize Lua state");
        return;
    }
    spdlog::info("Lua runtime initialized");
}

LuaRuntime::~LuaRuntime() = default;

void LuaRuntime::set_template_engine(TemplateEngine* engine) {
    if (!impl_) return;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->L) register_template(impl_->L, engine);
}

bool LuaRuntime::load_program(std::string_view name, std::string_view source) {
    if (!impl_ || !impl_->L) {
        return false;
    }

    std::lock_guard<std::mutex> lock(impl_->mutex);
    std::string prog_name(name);
    if (prog_name.empty()) {
        spdlog::error("Lua program name must not be empty");
        return false;
    }
    lua_State* L = impl_->L;

    lua_newtable(L);
    int env_index = lua_gettop(L);
    lua_newtable(L);
    lua_pushglobaltable(L);
    lua_setfield(L, -2, "__index");
    lua_setmetatable(L, env_index);

    if (luaL_loadbuffer(L, source.data(), source.size(), prog_name.c_str()) != LUA_OK) {
        spdlog::error("Failed to load Lua program '{}': {}", prog_name, lua_tostring(L, -1));
        lua_pop(L, 2);
        return false;
    }

    lua_pushvalue(L, env_index);
    if (lua_setupvalue(L, -2, 1) == nullptr) {
        spdlog::error("Lua program '{}' could not bind environment", prog_name);
        lua_pop(L, 2);
        return false;
    }

    if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
        spdlog::error("Failed to execute Lua program '{}': {}", prog_name, lua_tostring(L, -1));
        lua_pop(L, 2);
        return false;
    }

    lua_getfield(L, env_index, "handle");
    if (!lua_isfunction(L, -1)) {
        spdlog::error("Lua program '{}' does not define handle()", prog_name);
        lua_pop(L, 2);
        return false;
    }

    LuaProgram program;
    program.handle_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    if (auto existing = impl_->programs.find(prog_name); existing != impl_->programs.end()) {
        if (existing->second.handle_ref != LUA_NOREF) {
            luaL_unref(L, LUA_REGISTRYINDEX, existing->second.handle_ref);
        }
        existing->second = program;
    } else {
        impl_->programs.emplace(std::move(prog_name), program);
    }
    lua_pop(L, 1);
    spdlog::info("Loaded Lua program '{}'", name);
    return true;
}

std::optional<Response> LuaRuntime::execute(std::string_view name, const Request& req) {
    if (!impl_ || !impl_->L) {
        return Response::error(500, "Lua runtime unavailable");
    }

    std::lock_guard<std::mutex> lock(impl_->mutex);
    auto it = impl_->programs.find(std::string(name));
    if (it == impl_->programs.end()) {
        spdlog::warn("Program '{}' not found in Lua runtime", name);
        return std::nullopt;
    }

    lua_State* L = impl_->L;
    lua_rawgeti(L, LUA_REGISTRYINDEX, it->second.handle_ref);
    copy_request_to_lua(L, req);

    if (lua_pcall(L, 1, 1, 0) != LUA_OK) {
        spdlog::error("Lua program '{}' error: {}", name, lua_tostring(L, -1));
        lua_pop(L, 1);
        return Response::error(500, "Internal script error");
    }

    auto response = response_from_lua(L, -1);
    lua_pop(L, 1);
    return response;
}

bool LuaRuntime::has_program(std::string_view name) const {
    if (!impl_) return false;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->programs.find(std::string(name)) != impl_->programs.end();
}

} // namespace domhttp
