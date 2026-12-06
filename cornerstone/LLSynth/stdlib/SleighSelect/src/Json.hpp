// Tiny ordered JSON value used by the selection output.
//
// Only the shapes this library needs are modelled: null, bool, integer, string,
// array, and object with insertion-ordered keys.  Keeping the writer local
// avoids a third-party JSON dependency and makes output deterministic.
#ifndef LLSYNTH_SLEIGHSELECT_JSON_HPP
#define LLSYNTH_SLEIGHSELECT_JSON_HPP

#include <string>
#include <utility>
#include <vector>

namespace sleighsel {

struct JsonValue {
    enum class Type { Null, Bool, Int, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    long long number = 0;
    std::string string;
    std::vector<JsonValue> array;
    std::vector<std::pair<std::string, JsonValue>> object;

    static JsonValue null();
    static JsonValue booleanValue(bool value);
    static JsonValue numberValue(long long value);
    static JsonValue stringValue(std::string value);
    static JsonValue arrayValue();
    static JsonValue objectValue();

    // Object insertion; a repeated key keeps its first position and replaces
    // the value, matching how the callers build fixed schemas.
    void add(std::string key, JsonValue value);
    void push(JsonValue value);
};

std::string writeJson(const JsonValue &value, bool pretty = true);

} // namespace sleighsel

#endif // LLSYNTH_SLEIGHSELECT_JSON_HPP
