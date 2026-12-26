#include "records.hpp"

#include <cctype>
#include <set>

namespace quoinstone::document::records {
namespace {
bool valid_name(const std::string& s) {
    auto letter = [](unsigned char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
    if (s.empty() || !(letter(static_cast<unsigned char>(s[0])) || s[0] == '_')) return false;
    for (unsigned char c : s) if (!(letter(c) || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    return true;
}
void name_check(const std::string& s) { if (!valid_name(s)) throw Error("invalid name: " + s); }
}
struct Value::Node {
    Kind kind;
    std::string name;
    Fields fields;
    Payload payload;
    std::shared_ptr<const void> object;
    std::shared_ptr<Node> prototype;
    std::int64_t integer = 0;
    explicit Node(Kind k) : kind(k) {}
};
Value Value::text(std::string s) { auto n = std::make_shared<Node>(Kind::Text); n->name = std::move(s); return Value(n); }
Value Value::string(std::string s) { auto n = std::make_shared<Node>(Kind::String); n->name = std::move(s); return Value(n); }
Value Value::integer(std::int64_t i) { auto n = std::make_shared<Node>(Kind::Integer); n->integer = i; return Value(n); }
Value Value::record(Fields f) { for (const auto& x : f) name_check(x.first); auto n = std::make_shared<Node>(Kind::Record); n->fields = std::move(f); return Value(n); }
Value Value::variant(std::string t, Payload p) { name_check(t); auto n = std::make_shared<Node>(Kind::Variant); n->name = std::move(t); n->payload = std::move(p); return Value(n); }
Value Value::opaque(std::string t, std::shared_ptr<const void> p) { name_check(t); if (!p) throw Error("null opaque value"); auto n = std::make_shared<Node>(Kind::Opaque); n->name = std::move(t); n->object = std::move(p); return Value(n); }
Value::Kind Value::kind() const { return node_->kind; }
const std::string& Value::as_text() const { if (kind() != Kind::Text && kind() != Kind::String) throw Error("expected text"); return node_->name; }
std::int64_t Value::as_integer() const { if (kind() != Kind::Integer) throw Error("expected integer"); return node_->integer; }
const Value::Fields& Value::fields() const { if (kind() != Kind::Record) throw Error("expected record"); return node_->fields; }
const Value& Value::own_field(const std::string& key) const { const auto& f = fields(); auto i = f.find(key); if (i == f.end()) throw Error("missing own field: " + key); return i->second; }
bool Value::has_own(const std::string& key) const { return fields().count(key) != 0; }
Value Value::field(const std::string& key) const {
    (void)fields(); std::set<const Node*> seen; auto n = node_;
    while (n) {
        if (!seen.insert(n.get()).second) throw Error("prototype cycle");
        if (seen.size() > 4096) throw Error("prototype depth limit exceeded");
        auto i = n->fields.find(key); if (i != n->fields.end()) return i->second;
        n = n->prototype;
    }
    throw Error("missing field: " + key);
}
void Value::set_field(const std::string& key, Value v) const { (void)fields(); name_check(key); node_->fields.insert_or_assign(key, std::move(v)); }
void Value::erase_field(const std::string& key) const { (void)fields(); node_->fields.erase(key); }
void Value::clear_fields() const { (void)fields(); node_->fields.clear(); }
bool Value::has_prototype() const { (void)fields(); return bool(node_->prototype); }
Value Value::prototype() const { (void)fields(); if (!node_->prototype) throw Error("missing prototype"); return Value(node_->prototype); }
void Value::set_prototype(const Value& p) const {
    (void)fields(); (void)p.fields(); std::set<const Node*> seen; auto n = p.node_;
    while (n) { if (n == node_ || !seen.insert(n.get()).second) throw Error("prototype cycle"); if (seen.size() > 4096) throw Error("prototype depth limit exceeded"); n = n->prototype; }
    node_->prototype = p.node_;
}
void Value::clear_prototype() const { (void)fields(); node_->prototype.reset(); }
bool Value::same_identity(const Value& v) const { return node_ == v.node_; }
const std::string& Value::tag() const { if (kind() != Kind::Variant) throw Error("expected variant"); return node_->name; }
const Value::Payload& Value::payload() const { if (kind() != Kind::Variant) throw Error("expected variant"); return node_->payload; }
const std::string& Value::opaque_type() const { if (kind() != Kind::Opaque) throw Error("expected opaque value"); return node_->name; }
std::shared_ptr<const void> Value::opaque_object() const { if (kind() != Kind::Opaque) throw Error("expected opaque value"); return node_->object; }
void Service::bind(const std::string& n, Value v) { name_check(n); if (!bindings_.count(n) && bindings_.size() >= limits_.bindings) throw Error("binding limit exceeded"); bindings_.insert_or_assign(n, std::move(v)); }
const Value& Service::lookup(const std::string& n) const { auto i = bindings_.find(n); if (i == bindings_.end()) throw Error("unbound name: " + n); return i->second; }

namespace {
// This is a byte-level, brace-group grammar, not a TeX tokenizer. A backslash
// escapes the following character only while finding group boundaries.
struct Cursor {
    const std::string& s; std::size_t pos = 0;
    void ws() { while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos; }
    bool done() { ws(); return pos == s.size(); }
    std::string group() {
        ws(); if (pos == s.size() || s[pos++] != '{') throw Error("expected brace group");
        std::size_t start = pos, nesting = 1;
        while (pos < s.size()) {
            char c = s[pos++];
            if (c == '\\' && pos < s.size() && (s[pos] == '{' || s[pos] == '}' || s[pos] == '\\')) { ++pos; continue; }
            if (c == '{') ++nesting;
            if (c == '}' && --nesting == 0) return s.substr(start, pos - start - 1);
        }
        throw Error("unclosed brace group");
    }
    std::string command() {
        ws(); if (pos == s.size() || s[pos++] != '\\') throw Error("expected command");
        auto start = pos; while (pos < s.size() && std::isalpha(static_cast<unsigned char>(s[pos]))) ++pos;
        if (start == pos) throw Error("expected command name");
        return s.substr(start, pos - start);
    }
    void end() { if (!done()) throw Error("trailing input"); }
};
struct Evaluator {
    const Service::Limits& lim; std::size_t steps = 0;
    void tick(std::size_t depth) { if (depth > lim.depth) throw Error("depth limit exceeded"); if (++steps > lim.steps) throw Error("step limit exceeded"); }
    void item(std::size_t n) { if (n > lim.items) throw Error("item limit exceeded"); }
    Value eval(const std::string& s, const Service::Bindings& env, std::size_t depth) {
        tick(depth); Cursor c{s}; auto cmd = c.command();
        if (cmd == "text") { auto t = c.group(); c.end(); return Value::text(std::move(t)); }
        if (cmd == "var") { auto n = c.group(); c.end(); name_check(n); auto i = env.find(n); if (i == env.end()) throw Error("unbound name: " + n); return i->second; }
        if (cmd == "record") {
            auto list = c.group(); c.end(); Cursor l{list}; Value::Fields f; std::size_t count = 0;
            while (!l.done()) { item(++count); auto n = l.group(); name_check(n); auto expr = l.group(); if (f.count(n)) throw Error("duplicate field: " + n); f.emplace(n, eval(expr, env, depth + 1)); }
            return Value::record(std::move(f));
        }
        if (cmd == "variant") {
            auto tag = c.group(); name_check(tag); auto list = c.group(); c.end(); Cursor l{list}; Value::Payload p;
            while (!l.done()) { item(p.size() + 1); auto expr = l.group(); p.push_back(eval(expr, env, depth + 1)); }
            return Value::variant(std::move(tag), std::move(p));
        }
        if (cmd == "get") { auto e = c.group(); auto n = c.group(); c.end(); name_check(n); return eval(e, env, depth + 1).field(n); }
        if (cmd == "set") { auto e = c.group(); auto n = c.group(); auto x = c.group(); c.end(); name_check(n); auto target = eval(e, env, depth + 1); auto value = eval(x, env, depth + 1); if (!target.has_own(n)) item(target.fields().size() + 1); target.set_field(n, value); return target; }
        if (cmd == "prototype") { auto e = c.group(); auto p = c.group(); c.end(); auto target = eval(e, env, depth + 1); auto proto = eval(p, env, depth + 1); target.set_prototype(proto); return target; }
        if (cmd == "own") { auto e = c.group(); auto n = c.group(); c.end(); name_check(n); auto target = eval(e, env, depth + 1); return target.own_field(n); }
        if (cmd == "receive") {
            auto e = c.group(); auto receiver = c.group(); auto list = c.group(); auto body = c.group(); c.end(); name_check(receiver);
            auto v = eval(e, env, depth + 1); (void)v.fields(); Cursor l{list}; auto scope = env; scope.insert_or_assign(receiver, v); std::set<std::string> seen{receiver}; std::size_t count = 0;
            while (!l.done()) { item(++count); auto field = l.group(); auto name = l.group(); name_check(field); name_check(name); if (!seen.insert(name).second) throw Error("duplicate binding: " + name); scope.insert_or_assign(name, v.field(field)); }
            if (scope.size() > lim.bindings) throw Error("binding limit exceeded");
            return eval(body, scope, depth + 1);
        }
        if (cmd == "case") {
            auto e = c.group(); auto list = c.group(); c.end(); auto v = eval(e, env, depth + 1); auto tag = v.tag(); Cursor l{list}; std::set<std::string> tags; std::size_t count = 0; bool found = false; std::string selected, names;
            while (!l.done()) { item(++count); auto t = l.group(); name_check(t); auto ns = l.group(); auto b = l.group(); if (!tags.insert(t).second) throw Error("duplicate case: " + t); if (t == tag) { found = true; names = std::move(ns); selected = std::move(b); } }
            if (!found) throw Error("no case for: " + tag);
            Cursor n{names}; auto scope = env; std::set<std::string> seen; std::size_t i = 0;
            while (!n.done()) { item(i + 1); auto name = n.group(); name_check(name); if (!seen.insert(name).second) throw Error("duplicate binding: " + name); if (i >= v.payload().size()) throw Error("case arity mismatch"); scope.insert_or_assign(name, v.payload()[i++]); }
            if (i != v.payload().size()) throw Error("case arity mismatch");
            if (scope.size() > lim.bindings) throw Error("binding limit exceeded");
            return eval(selected, scope, depth + 1);
        }
        throw Error("unknown command: " + cmd);
    }
};
}
Value Service::eval(const std::string& s) const { if (s.size() > limits_.input_bytes) throw Error("input limit exceeded"); Evaluator evaluator{limits_}; return evaluator.eval(s, bindings_, 1); }
} // namespace quoinstone::document::records
