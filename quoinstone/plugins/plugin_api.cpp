#include "plugin_api.h"
#include <unordered_map>
#include <string>
#include <iostream>

namespace {
std::unordered_map<DOMTeXState*, std::unordered_map<std::string, std::string>> g_state_aux;
}

void domtex_state_set_aux(DOMTeXState* state, const char* key, const char* value) {
    if (!state || !key || !value) return;
    g_state_aux[state][key] = value;
}

const char* domtex_state_get_aux(DOMTeXState* state, const char* key) {
    if (!state || !key) return nullptr;
    auto state_it = g_state_aux.find(state);
    if (state_it == g_state_aux.end()) return nullptr;
    auto it = state_it->second.find(key);
    return it == state_it->second.end() ? nullptr : it->second.c_str();
}

void domtex_state_log(DOMTeXState* state, const char* message) {
    if (!state || !message) return;
    std::clog << "[domtex] " << message << '\n';
}

void domtex_state_warn(DOMTeXState* state, const char* message) {
    if (!state || !message) return;
    std::clog << "[domtex:warn] " << message << '\n';
}

void domtex_state_error(DOMTeXState* state, const char* message) {
    if (!state || !message) return;
    std::clog << "[domtex:error] " << message << '\n';
}
