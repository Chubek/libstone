#include "tria_embed.h"
#include <lauxlib.h>
#include <lua.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>

#define GRAMMAR_MT "tria.grammar"
#define DOCUMENT_MT "tria.document"

static void set_integer(lua_State *L, const char *key, size_t value) {
    lua_pushinteger(L, (lua_Integer)value);
    lua_setfield(L, -2, key);
}

static void set_string(lua_State *L, const char *key, const char *value) {
    lua_pushstring(L, value);
    lua_setfield(L, -2, key);
}

static int push_error(lua_State *L, const char *message,
                      size_t offset, size_t line, size_t column) {
    lua_pushnil(L);
    lua_createtable(L, 0, 4);
    set_integer(L, "offset", offset);
    set_integer(L, "line", line);
    set_integer(L, "column", column);
    set_string(L, "message", message);
    return 2;
}

static int nul_error(lua_State *L, const char *text, const char *nul, const char *message) {
    size_t line = 1, column = 1;
    for (const char *p = text; p < nul; ++p) {
        if (*p == '\n') {
            ++line;
            column = 1;
        } else {
            ++column;
        }
    }
    return push_error(L, message, (size_t)(nul - text), line, column);
}

static const char *check_string(lua_State *L, int index, size_t *length) {
    luaL_checktype(L, index, LUA_TSTRING);
    const char *text = lua_tolstring(L, index, length);
    luaL_argcheck(L, (uintmax_t)*length < (uintmax_t)LUA_MAXINTEGER,
                  index, "string is too long");
    return text;
}

static int grammar_gc(lua_State *L) {
    tr_grammar **grammar = luaL_checkudata(L, 1, GRAMMAR_MT);
    tr_free(*grammar);
    *grammar = NULL;
    return 0;
}

static int document_gc(lua_State *L) {
    tr_document **document = luaL_checkudata(L, 1, DOCUMENT_MT);
    tr_document_free(*document);
    *document = NULL;
    return 0;
}

static int compile(lua_State *L) {
    size_t length;
    const char *source = check_string(L, 1, &length);
    const char *nul = memchr(source, 0, length);
    if (nul) return nul_error(L, source, nul, "NUL in grammar");

    tr_grammar **grammar = lua_newuserdata(L, sizeof *grammar);
    *grammar = NULL;
    luaL_setmetatable(L, GRAMMAR_MT);

    tr_error error;
    *grammar = tr_compile(source, &error);
    if (!*grammar)
        return push_error(L, error.message, error.offset, error.line, error.column);
    return 1;
}

static int parse(lua_State *L) {
    tr_grammar **grammar = luaL_checkudata(L, 1, GRAMMAR_MT);
    luaL_argcheck(L, *grammar != NULL, 1, "released grammar");
    size_t length;
    const char *input = check_string(L, 2, &length);
    const char *start = NULL;
    if (!lua_isnoneornil(L, 3)) {
        size_t start_length;
        start = check_string(L, 3, &start_length);
        const char *nul = memchr(start, 0, start_length);
        if (nul) return nul_error(L, start, nul, "NUL in start rule");
    }

    /* Protect the document if Lua runs out of memory while creating captures. */
    tr_document **document = lua_newuserdata(L, sizeof *document);
    *document = NULL;
    luaL_setmetatable(L, DOCUMENT_MT);

    tr_error error;
    *document = tr_document_parse(*grammar, start, input, length, &error);
    if (!*document)
        return push_error(L, error.message, error.offset, error.line, error.column);
    const tr_tree *tree = tr_document_tree(*document);
    const char *bytes = tr_document_input(*document, NULL);
    if ((uintmax_t)tree->count >= (uintmax_t)LUA_MAXINTEGER)
        return luaL_error(L, "too many captures");

    lua_createtable(L, tree->count <= INT_MAX ? (int)tree->count : 0, 0);
    for (size_t i = 0; i < tree->count; ++i) {
        const tr_node *node = &tree->nodes[i];
        lua_createtable(L, 0, 5);
        set_string(L, "name", node->name);
        set_integer(L, "begin", node->begin);
        set_integer(L, "end", node->end);
        /* Byte spans are zero-based; subtree links index the Lua array. */
        lua_pushinteger(L, (lua_Integer)node->next + 1);
        lua_setfield(L, -2, "next");
        lua_pushlstring(L, bytes + node->begin, node->end - node->begin);
        lua_setfield(L, -2, "text");
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    tr_document_free(*document);
    *document = NULL;
    return 1;
}

#ifdef _WIN32
__declspec(dllexport)
#endif
int luaopen_tria(lua_State *L) {
    static const luaL_Reg methods[] = {
        {"parse", parse},
        {NULL, NULL}
    };
    static const luaL_Reg functions[] = {
        {"compile", compile},
        {"parse", parse},
        {NULL, NULL}
    };
    luaL_checkversion(L);

    luaL_newmetatable(L, GRAMMAR_MT);
    lua_pushcfunction(L, grammar_gc);
    lua_setfield(L, -2, "__gc");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    luaL_newlib(L, methods);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);

    luaL_newmetatable(L, DOCUMENT_MT);
    lua_pushcfunction(L, document_gc);
    lua_setfield(L, -2, "__gc");
    lua_pop(L, 1);

    luaL_newlib(L, functions);
    return 1;
}
