#include "plugin_api.h"
#include <unordered_map>
#include <string>
#include <iostream>

namespace {
std::unordered_map<QuoTeXState*, std::unordered_map<std::string, std::string>> g_state_aux;
}

void quotex_state_set_aux(QuoTeXState* state, const char* key, const char* value) {
    if (!state || !key || !value) return;
    g_state_aux[state][key] = value;
}

const char* quotex_state_get_aux(QuoTeXState* state, const char* key) {
    if (!state || !key) return nullptr;
    auto state_it = g_state_aux.find(state);
    if (state_it == g_state_aux.end()) return nullptr;
    auto it = state_it->second.find(key);
    return it == state_it->second.end() ? nullptr : it->second.c_str();
}

void quotex_state_log(QuoTeXState* state, const char* message) {
    if (!state || !message) return;
    std::clog << "[quotex] " << message << '\n';
}

void quotex_state_warn(QuoTeXState* state, const char* message) {
    if (!state || !message) return;
    std::clog << "[quotex:warn] " << message << '\n';
}

void quotex_state_error(QuoTeXState* state, const char* message) {
    if (!state || !message) return;
    std::clog << "[quotex:error] " << message << '\n';
}
