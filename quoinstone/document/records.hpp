#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace quoinstone::document::records {

class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Values share identity for records. Opaque values let the host retain native closures
// without converting them to TeX text. Their interpretation belongs to the host.
class Value {
public:
    enum class Kind { Text, Record, Variant, Opaque, String, Integer };
    using Fields = std::map<std::string, Value>;
    using Payload = std::vector<Value>;
    static Value text(std::string text);
    static Value string(std::string text);
    static Value integer(std::int64_t number);
    static Value record(Fields fields);
    static Value variant(std::string tag, Payload payload = {});
    static Value opaque(std::string type, std::shared_ptr<const void> object);
    Kind kind() const;
    const std::string& as_text() const;
    std::int64_t as_integer() const;
    const void* identity() const { return node_.get(); }
    const Fields& fields() const; // own fields only
    const Value& own_field(const std::string& name) const;
    Value field(const std::string& name) const; // follows prototype chain
    bool has_own(const std::string& name) const;
    void set_field(const std::string& name, Value value) const;
    void erase_field(const std::string& name) const;
    void clear_fields() const;
    bool has_prototype() const;
    Value prototype() const;
    void set_prototype(const Value& prototype) const;
    void clear_prototype() const;
    bool same_identity(const Value& other) const;
    const std::string& tag() const;
    const Payload& payload() const;
    const std::string& opaque_type() const;
    std::shared_ptr<const void> opaque_object() const;
private:
    struct Node;
    explicit Value(std::shared_ptr<Node> node) : node_(std::move(node)) {}
    std::shared_ptr<Node> node_;
};

// One service per document. Bindings persist across eval calls; receive/case
// bindings are lexical and never modify the document environment.
class Service {
public:
    using Bindings = std::map<std::string, Value>;
    struct Limits {
        std::size_t input_bytes = 65536;
        std::size_t depth = 64;
        std::size_t steps = 4096;
        std::size_t items = 256;
        std::size_t bindings = 1024;
    };
    Service() = default;
    explicit Service(Limits limits) : limits_(limits) {}
    void bind(const std::string& name, Value value);
    const Value& lookup(const std::string& name) const;
    Value eval(const std::string& expression) const;
private:
    Limits limits_;
    Bindings bindings_;
};
} // namespace quoinstone::document::records
