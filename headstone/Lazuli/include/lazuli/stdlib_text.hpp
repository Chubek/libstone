#pragma once
/// Portable algorithms used by Lazuli's bundled standard library.
#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lazuli::stdlib_detail {
inline constexpr std::size_t text_limit = 16u * 1024u * 1024u;
inline void check_size(std::size_t n) {
    if (n > text_limit) throw std::length_error("standard library string limit exceeded");
}
inline bool ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}
inline bool ascii_alpha(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}
inline bool ascii_digit(unsigned char c) { return c >= '0' && c <= '9'; }
inline bool ascii_alnum(unsigned char c) { return ascii_alpha(c) || ascii_digit(c); }
inline int hexvalue(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
inline std::string hex_encode(std::string_view bytes) {
    check_size(bytes.size());
    std::string out;
    out.reserve(bytes.size() * 2);
    for (unsigned char c : bytes) {
        constexpr char hex[] = "0123456789abcdef";
        out.push_back(hex[c >> 4]); out.push_back(hex[c & 15]);
    }
    return out;
}
inline std::string b64_encode(std::string_view data, bool url = false,
                              bool padding = true, bool multiline = false) {
    check_size(data.size());
    constexpr std::string_view basic = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    constexpr std::string_view safe = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    auto alphabet = url ? safe : basic;
    std::string result;
    result.reserve(((data.size() + 2) / 3) * 4 + data.size() / 45 + 1);
    std::size_t line = 0;
    for (std::size_t i = 0; i < data.size();) {
        auto remaining = data.size() - i;
        auto a = static_cast<unsigned char>(data[i++]);
        unsigned b = remaining > 1 ? static_cast<unsigned char>(data[i++]) : 0;
        unsigned c = remaining > 2 ? static_cast<unsigned char>(data[i++]) : 0;
        result += alphabet[a >> 2];
        result += alphabet[((a & 3) << 4) | (b >> 4)];
        if (remaining > 1) result += alphabet[((b & 15) << 2) | (c >> 6)];
        else if (padding) result += '=';
        if (remaining > 2) result += alphabet[c & 63];
        else if (padding) result += '=';
        if (multiline && (line += 4) == 60) { result += '\n'; line = 0; }
    }
    if (multiline && line) result += '\n';
    return result;
}
inline std::string b64_decode(std::string_view data, bool strict = false, bool url = false) {
    check_size(data.size());
    auto value = [=](unsigned char c) {
        if (c >= 'A' && c <= 'Z') return int(c - 'A');
        if (c >= 'a' && c <= 'z') return int(c - 'a' + 26);
        if (c >= '0' && c <= '9') return int(c - '0' + 52);
        if (c == '+' || (url && c == '-')) return 62;
        if (c == '/' || (url && c == '_')) return 63;
        return -1;
    };
    std::string result;
    unsigned accumulator = 0, bits = 0, last = 0;
    std::size_t digits = 0, padding = 0;
    bool ended = false;
    for (unsigned char c : data) {
        if (c == '=') { ended = true; ++padding; continue; }
        auto v = value(c);
        if (v < 0 || ended) {
            if (strict) throw std::invalid_argument("invalid base64");
            if (ended) break;
            continue;
        }
        ++digits; last = static_cast<unsigned>(v);
        accumulator = (accumulator << 6) | last;
        bits += 6;
        if (bits >= 8) { bits -= 8; result.push_back(static_cast<char>((accumulator >> bits) & 255)); }
    }
    if (strict) {
        const auto mod = digits % 4;
        const auto required = mod == 2 ? 2u : mod == 3 ? 1u : 0u;
        if (mod == 1 || padding > 2 || (padding && padding != required) ||
            (!url && (padding != required || data.size() % 4)) ||
            (mod == 2 && (last & 15)) || (mod == 3 && (last & 3)))
            throw std::invalid_argument("invalid base64");
    }
    return result;
}
inline std::string percent_encode(std::string_view data, bool form) {
    check_size(data.size());
    std::string result;
    constexpr char hex[] = "0123456789ABCDEF";
    for (unsigned char c : data) {
        if (ascii_alnum(c) || c == '-' || c == '_' || c == '.' ||
            (form ? c == '*' : c == '~')) result += static_cast<char>(c);
        else if (form && c == ' ') result += '+';
        else { result += '%'; result += hex[c >> 4]; result += hex[c & 15]; }
    }
    return result;
}
inline std::string percent_decode(std::string_view data, bool form, bool strict = true) {
    check_size(data.size());
    std::string result;
    for (std::size_t i = 0; i < data.size(); ++i) {
        unsigned char c = data[i];
        if (c == '+' && form) result += ' ';
        else if (c == '%' && i + 2 < data.size() &&
                 hexvalue(data[i+1]) >= 0 && hexvalue(data[i+2]) >= 0) {
            result += static_cast<char>((hexvalue(data[i+1]) << 4) | hexvalue(data[i+2]));
            i += 2;
        } else {
            if (c == '%' && strict) throw std::invalid_argument("invalid percent escape");
            result += static_cast<char>(c);
        }
    }
    return result;
}
inline std::string html_escape(std::string_view data) {
    check_size(data.size());
    std::string result;
    for (char c : data) {
        switch(c) { case '&': result += "&amp;"; break; case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break; case '"': result += "&quot;"; break;
        case '\'': result += "&#39;"; break; default: result += c; break; }
    }
    return result;
}
inline std::string html_unescape(std::string_view data) {
    check_size(data.size());
    std::string result;
    for (std::size_t i = 0; i < data.size(); ++i) {
        bool matched = false;
        if (data[i] == '&') {
            for (auto [name,c] : std::array<std::pair<std::string_view,char>,6>{{
                {"&amp;",'&'},{"&lt;",'<'},{"&gt;",'>'},{"&quot;",'"'},{"&#39;",'\''},{"&apos;",'\''}}}) {
                if (data.substr(i,name.size()) == name) {
                    result += c; i += name.size() - 1; matched = true; break;
                }
            }
        }
        if (!matched) result += data[i];
    }
    return result;
}
inline std::string shell_escape(std::string_view data) {
    check_size(data.size());
    if (data.empty()) return "''";
    std::string out;
    for (unsigned char c : data) {
        if (ascii_alnum(c) || std::string_view("_-.,:/@+").find(c) != std::string_view::npos)
            out += char(c);
        else if (c == '\n') out += "'\n'";
        else { out += '\\'; out += char(c); }
    }
    return out;
}
inline std::vector<std::string> shell_split(std::string_view data) {
    check_size(data.size());
    std::vector<std::string> out;
    std::string word;
    bool started = false;
    char quote = 0;
    auto finish = [&]() { if(started) out.push_back(std::move(word)); word.clear(); started = false; };
    for (std::size_t i=0; i<data.size(); ++i) {
        char c=data[i];
        if (quote == '\'') {
            if(c == '\'') quote = 0;
            else word += c;
        } else if (quote == '"') {
            if(c == '"') quote = 0;
            else if(c == '\\' && i+1<data.size() && std::string_view("$`\"\\\n").find(data[i+1]) != std::string_view::npos) {
                if(data[++i] != '\n') word += data[i];
            } else word += c;
        } else if (ascii_space(static_cast<unsigned char>(c))) finish();
        else if(c == '\'' || c == '"') { quote=c; started=true; }
        else if(c == '\\') {
            if(++i==data.size()) throw std::invalid_argument("trailing shell escape");
            if(data[i]!='\n') { word+=data[i]; started=true; }
        } else { word+=c; started=true; }
    }
    if(quote) throw std::invalid_argument("unmatched shell quote");
    finish();
    return out;
}
using CsvField = std::optional<std::string>;
using CsvRow = std::vector<CsvField>;
inline std::vector<CsvRow> csv_parse(std::string_view data, char separator = ',') {
    check_size(data.size());
    std::vector<CsvRow> rows;
    CsvRow row;
    std::string field;
    bool quoted=false, in_quotes=false, closed=false, active=false;
    auto end_field=[&]() {
        row.push_back(quoted || !field.empty() ? CsvField(std::move(field)) : std::nullopt);
        field.clear(); quoted=false; closed=false; active=true;
    };
    auto end_row=[&]() {
        if(active || quoted || !field.empty() || !row.empty()) end_field();
        rows.push_back(std::move(row)); row.clear(); active=false;
    };
    for(std::size_t i=0;i<data.size();++i) {
        auto c=data[i];
        if(in_quotes) {
            if(c!='"') field+=c;
            else if(i+1<data.size() && data[i+1]=='"') { field+='"'; ++i; }
            else { in_quotes=false; closed=true; }
        } else if(c==separator) end_field();
        else if(c=='\r' || c=='\n') {
            if(c=='\r' && i+1<data.size() && data[i+1]=='\n') ++i;
            end_row();
        } else if(c=='"' && field.empty() && !closed) { quoted=true; in_quotes=true; active=true; }
        else {
            if(c=='"' || closed) throw std::invalid_argument("illegal CSV quoting");
            field+=c; active=true;
        }
    }
    if(in_quotes) throw std::invalid_argument("unclosed CSV quote");
    if(active || quoted || !field.empty() || !row.empty()) end_row();
    return rows;
}
inline std::string csv_emit(const CsvRow& row, char separator = ',') {
    std::string out;
    for(std::size_t i=0;i<row.size();++i) {
        if(i) out+=separator;
        if(!row[i]) continue;
        auto const& s=*row[i];
        if(s.empty() || s.find(separator)!=s.npos || s.find_first_of("\"\r\n")!=s.npos) {
            out+='"'; for(char c:s) { if(c=='"') out+='"'; out+=c; } out+='"';
        } else out+=s;
        check_size(out.size());
    }
    out+='\n'; return out;
}
}
