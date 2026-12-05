#pragma once

#include "Contracts.hpp"

namespace am8::amir {
namespace detail {

inline void string(std::string& out, std::string_view value) {
    constexpr std::string_view hex = "0123456789abcdef";
    out += '"';
    for (std::size_t i = 0; i < value.size(); ++i) {
        const auto c = static_cast<unsigned char>(value[i]);
        if (c >= 0x80) {
            const unsigned n = c >= 0xc2 && c <= 0xdf ? 2 :
                               c >= 0xe0 && c <= 0xef ? 3 :
                               c >= 0xf0 && c <= 0xf4 ? 4 : 0;
            if (n == 0 || value.size() - i < n)
                throw Error("cannot export AMIR: invalid UTF-8");
            const auto next = static_cast<unsigned char>(value[i + 1]);
            if ((c == 0xe0 && next < 0xa0) || (c == 0xed && next >= 0xa0) ||
                (c == 0xf0 && next < 0x90) || (c == 0xf4 && next >= 0x90))
                throw Error("cannot export AMIR: invalid UTF-8");
            for (unsigned j = 1; j < n; ++j)
                if ((static_cast<unsigned char>(value[i + j]) & 0xc0) != 0x80)
                    throw Error("cannot export AMIR: invalid UTF-8");
            out.append(value.substr(i, n));
            i += n - 1;
        } else if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
        } else if (c < 0x20) {
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else out += static_cast<char>(c);
    }
    out += '"';
}

inline void field(std::string& out, std::string_view key, std::string_view value) {
    string(out, key);
    out += ':';
    string(out, value);
}

inline void span(std::string& out, const Span& s) {
    out += "{";
    field(out, "file", s.file);
    out += ",\"begin\":" + std::to_string(s.begin) + ",\"end\":" + std::to_string(s.end);
    out += ",\"line\":" + std::to_string(s.line) + ",\"column\":" + std::to_string(s.column);
    out += "}";
}

template<class T, class Fn>
inline void array(std::string& out, const std::vector<T>& values, Fn write) {
    out += '[';
    bool first = true;
    for (const auto& value : values) {
        if (!first) out += ',';
        first = false;
        write(out, value);
    }
    out += ']';
}

template<class T, class Fn>
inline void optional(std::string& out, const std::optional<T>& value, Fn write) {
    if (value) write(out, *value);
    else out += "null";
}

inline std::string_view kind(TypeKind k) {
    switch (k) {
    case TypeKind::named: return "named";
    case TypeKind::pointer: return "pointer";
    case TypeKind::array: return "array";
    case TypeKind::function: return "function";
    case TypeKind::opaque: return "opaque";
    }
    throw Error("unknown AMIR type kind");
}
inline std::string_view kind(ExprKind k) {
    switch (k) {
    case ExprKind::name: return "name";
    case ExprKind::number: return "number";
    case ExprKind::string: return "string";
    case ExprKind::call: return "call";
    case ExprKind::unary: return "unary";
    case ExprKind::binary: return "binary";
    case ExprKind::field: return "field";
    case ExprKind::ptr_field: return "ptr_field";
    case ExprKind::index: return "index";
    case ExprKind::opaque: return "opaque";
    }
    throw Error("unknown AMIR expression kind");
}
inline std::string_view kind(StmtKind k) {
    switch (k) {
    case StmtKind::block: return "block";
    case StmtKind::local: return "local";
    case StmtKind::assign: return "assign";
    case StmtKind::branch: return "branch";
    case StmtKind::loop: return "loop";
    case StmtKind::return_: return "return";
    case StmtKind::expression: return "expression";
    case StmtKind::opaque: return "opaque";
    }
    throw Error("unknown AMIR statement kind");
}
inline std::string_view kind(DeclKind k) {
    switch (k) {
    case DeclKind::constant: return "constant";
    case DeclKind::alias: return "alias";
    case DeclKind::record: return "record";
    case DeclKind::enum_: return "enum";
    case DeclKind::function: return "function";
    case DeclKind::variable: return "variable";
    case DeclKind::external: return "external";
    case DeclKind::raw_c: return "raw_c";
    case DeclKind::raw_cpp: return "raw_cpp";
    }
    throw Error("unknown AMIR declaration kind");
}

inline void type(std::string& out, const Type& t) {
    out += '{'; field(out, "kind", kind(t.kind)); out += ',';
    field(out, "name", t.name);
    out += t.is_const ? ",\"is_const\":true" : ",\"is_const\":false";
    out += t.is_volatile ? ",\"is_volatile\":true" : ",\"is_volatile\":false";
    out += ",\"extent\":" + std::to_string(t.extent) + ",\"children\":";
    array(out, t.children, type);
    out += ",\"span\":"; span(out, t.span); out += '}';
}
inline void expr(std::string& out, const Expr& e) {
    out += '{'; field(out, "kind", kind(e.kind)); out += ',';
    field(out, "text", e.text);
    out += ",\"children\":"; array(out, e.children, expr);
    out += ",\"span\":"; span(out, e.span); out += '}';
}
inline void stmt(std::string& out, const Stmt& s) {
    out += '{'; field(out, "kind", kind(s.kind)); out += ',';
    field(out, "text", s.text);
    out += ",\"type\":";
    if (s.kind == StmtKind::local) type(out, s.type); else out += "null";
    out += ",\"expressions\":"; array(out, s.expressions, expr);
    out += ",\"children\":"; array(out, s.children, stmt);
    out += ",\"span\":"; span(out, s.span); out += '}';
}
inline void decl(std::string& out, const Decl& d) {
    out += '{'; field(out, "kind", kind(d.kind)); out += ',';
    field(out, "name", d.name);
    out += ",\"type\":";
    if (d.kind == DeclKind::alias || d.kind == DeclKind::function ||
        d.kind == DeclKind::variable || d.kind == DeclKind::external) type(out, d.type);
    else out += "null";
    out += ",\"parameters\":";
    array(out, d.parameters, [](std::string& dest, const Parameter& p) {
        dest += '{'; field(dest, "name", p.name);
        dest += ",\"type\":"; type(dest, p.type);
        dest += ",\"span\":"; span(dest, p.span); dest += '}';
    });
    out += ",\"enumerators\":";
    array(out, d.enumerators, [](std::string& dest, const auto& item) {
        dest += '{'; field(dest, "name", item.first);
        dest += ",\"value\":"; optional(dest, item.second, expr); dest += '}';
    });
    out += ",\"initializer\":"; optional(out, d.initializer, expr);
    out += ",\"body\":"; optional(out, d.body, stmt);
    out += ','; field(out, "raw", d.raw);
    out += d.exported ? ",\"exported\":true" : ",\"exported\":false";
    out += ",\"span\":"; span(out, d.span); out += '}';
}
inline void dep(std::string& out, const Dependency& d) {
    out += '{'; field(out, "name", d.name); out += ',';
    field(out, "header", d.header); out += ',';
    field(out, "context", d.context == Context::c ? "c" : d.context == Context::cpp ? "cpp" : "compiler");
    out += ','; field(out, "kind", d.kind == DependencyKind::system ? "system" :
                                   d.kind == DependencyKind::bundled ? "bundled" : "external");
    out += ','; field(out, "conditions", d.conditions);
    out += ",\"requires_names\":"; array(out, d.requires_names, string);
    out += ",\"include_roots\":"; array(out, d.include_roots, string);
    out += ",\"libraries\":"; array(out, d.libraries, string);
    out += ','; field(out, "bundled_source", d.bundled_source);
    out += ','; field(out, "adapter_source", d.adapter_source);
    out += ",\"span\":"; span(out, d.span); out += '}';
}

} // namespace detail

inline std::string serialize(const Unit& unit, Mode mode = Mode::api) {
    using namespace detail;
    if (mode == Mode::cli && !unit.entry) fail(unit.span, "CLI mode needs an entry");
    std::string out = "{\"amir\":\"1.0\",\"source_semantics\":\"am8-c\",";
    field(out, "name", unit.name); out += ',';
    field(out, "mode", mode == Mode::cli ? "cli" : "api");
    out += ",\"entry\":";
    if (unit.entry) {
        string(out, unit.entry->text);
        out += unit.entry->raw ? ",\"entry_raw\":true" : ",\"entry_raw\":false";
        out += ",\"entry_span\":"; span(out, unit.entry->span);
    } else out += "null";
    out += ",\"dependencies\":"; array(out, unit.dependencies, dep);
    out += ",\"declarations\":"; array(out, unit.declarations, decl);
    out += ",\"span\":"; span(out, unit.span);
    out += "}\n";
    return out;
}

} // namespace am8::amir
