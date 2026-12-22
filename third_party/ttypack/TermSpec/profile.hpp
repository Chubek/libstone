#pragma once
#include <TTyTk/TTyTk-TermCap.hpp>
#include <TTyUtils/TTyUtils-Config.hpp>
#include <cctype>
#include <charconv>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
namespace ts {
using namespace std;
using namespace ttytk;
inline void check(bool b, string msg = "invalid TermSpec data") {
  if (!b)
    throw runtime_error(msg);
}
inline string readfile(string path) {
  ifstream f(path, ios::binary | ios::ate);
  check(f && f.tellg() >= 0 && f.tellg() <= 16777216, "cannot read " + path);
  string s(size_t(f.tellg()), 0);
  f.seekg(0);
  check(bool(f.read(s.data(), s.size())));
  return s;
}
inline int number(string_view s) {
  int n;
  auto [p, e] = from_chars(s.data(), s.data() + s.size(), n);
  check(e == errc{} && p == s.end(), "bad integer");
  return n;
}
struct Cap {
  string type, value, origin = "profile", args = "";
  bool operator==(const Cap &) const = default;
  string encode(const vector<int> &a) const {
    check(type == "seq" || type == "ti" || type == "tc", "not an operation");
    check(a.size() <= 9 && (type != "seq" || args.size() == a.size()),
          "wrong arity");
    for (size_t i = 0; i < args.size(); i++)
      check(a[i] >= 0 && a[i] <= (args[i] == 'b' ? 255 : 65535),
            "argument outside range");
    if (type == "tc")
      return a.empty() ? value
                       : termcap::tgoto(value, a.size() > 1 ? a[1] : 0, a[0]);
    auto out = terminfo::tparm(value, a);
    check(out.size() <= 1048576);
    return out;
  }
};
using Profile = map<string, Cap>;
using DB = map<string, Profile>;
inline string pack(const DB &db) {
  string s = "TDB1";
  auto word = [&](size_t n) {
    check(n <= 16777216);
    for (int i = 0; i < 4; i++)
      s += char(n >> (8 * i));
  };
  auto field = [&](const string &v) {
    word(v.size());
    s += v;
  };
  word(db.size());
  for (auto &[name, p] : db) {
    field(name);
    word(p.size());
    for (auto &[key, c] : p) {
      field(key);
      field(c.type);
      field(c.value);
      field(c.origin);
      field(c.args);
    }
  }
  check(s.size() <= 16777216);
  return s;
}
inline DB unpack(string_view s) {
  check(s.starts_with("TDB1"));
  s.remove_prefix(4);
  auto word = [&]() {
    check(s.size() >= 4);
    unsigned n = 0;
    for (int i = 0; i < 4; i++)
      n |= unsigned((unsigned char)s[i]) << (8 * i);
    s.remove_prefix(4);
    return n;
  };
  auto field = [&]() {
    auto n = word();
    check(n <= s.size() && n <= 65536);
    string v(s.substr(0, n));
    s.remove_prefix(n);
    return v;
  };
  DB d;
  auto count = word();
  check(count && count <= 1024);
  while (count--) {
    auto name = field();
    check(!name.empty() && !d.contains(name));
    auto &p = d[name];
    auto n = word();
    check(n <= 8192);
    while (n--) {
      auto k = field();
      Cap c{field(), field(), field(), field()};
      check(!k.empty() && !p.contains(k) && c.args.size() <= 9 &&
            c.args.find_first_not_of("bw") == string::npos);
      check(c.type == "seq" || c.type == "ti" || c.type == "tc" ||
            c.type == "bool" || c.type == "num" || c.type == "str");
      check(c.type == "seq" || c.args.empty());
      check(c.origin == "profile" || c.origin == "terminfo" ||
            c.origin == "termcap");
      if (c.type == "bool")
        check(c.value == "true" || c.value == "false" || c.value == "unknown");
      if (c.type == "num")
        number(c.value);
      p[k] = move(c);
    }
  }
  check(s.empty());
  return d;
}
class Compiler {
  string_view src;
  string tok;
  size_t line = 1;
  map<string, Profile> traits;
  size_t budget = 32 * 1024 * 1024;
  void charge(const string &key, const Cap &c) {
    size_t cost = key.size() + c.value.size() + 256;
    check(cost <= budget && key.size() <= 1024 && c.value.size() <= 65536,
          "profile expansion too large");
    budget -= cost;
  }
  void next() {
    tok.clear();
    while (!src.empty()) {
      char c = src.front();
      if (c == '#') {
        src.remove_prefix(min(src.size(), src.find('\n')));
        continue;
      }
      if (!isspace((unsigned char)c))
        break;
      line += c == '\n';
      src.remove_prefix(1);
    }
    if (src.empty())
      return;
    size_t n = 1;
    if (src[0] == '"') {
      while (n < src.size() && src[n] != '"') {
        if (src[n] == '\\')
          ++n;
        ++n;
      }
      check(n < src.size(), "unterminated string");
      ++n;
    } else if (isalnum((unsigned char)src[0]) || src[0] == '_') {
      while (n < src.size() &&
             (isalnum((unsigned char)src[n]) ||
              string_view("_.-").find(src[n]) != string_view::npos))
        ++n;
    }
    tok = src.substr(0, n);
    src.remove_prefix(n);
  }
  string take() {
    check(!tok.empty(), "unexpected end");
    auto v = tok;
    next();
    return v;
  }
  bool eat(string_view v) {
    if (tok != v)
      return false;
    next();
    return true;
  }
  void need(string v) { check(eat(v), "expected " + v + " near " + tok); }
  string id() {
    auto v = take();
    check(isalpha((unsigned char)v[0]) || v[0] == '_', "expected name");
    return v;
  }
  string literal() {
    auto v = take();
    check(v[0] == '"', "expected string");
    return termcap::detail::unescape(string_view(v).substr(1, v.size() - 2));
  }
  Cap value() {
    map<string, string> vars;
    Cap c{"seq", ""};
    if (eat("(")) {
      do {
        auto k = id();
        need(":");
        auto t = take();
        check((t == "u8" || t == "u16") && !vars.contains(k) && vars.size() < 9,
              "invalid parameter");
        c.args += t == "u8" ? 'b' : 'w';
        vars[k] = "%p" + to_string(vars.size() + 1);
      } while (eat(","));
      need(")");
    }
    need("=");
    if (tok == "true" || tok == "false" || tok == "unknown") {
      check(vars.empty());
      return {"bool", take()};
    }
    if (!tok.empty() && isdigit((unsigned char)tok[0])) {
      check(vars.empty());
      return {"num", to_string(number(take()))};
    }
    if (eat("text")) {
      check(vars.empty());
      return {"str", literal()};
    }
    bool csi = eat("CSI");
    bool call = csi || eat("bytes");
    if (call)
      need("(");
    if (csi)
      c.value = "\033[";
    bool last = false;
    do {
      if (tok.starts_with('"')) {
        for (char b : literal()) {
          c.value += b;
          if (b == '%')
            c.value += '%';
        }
        last = false;
      } else {
        check(call);
        if (last && csi)
          c.value += ';';
        last = true;
        if (vars.contains(tok)) {
          c.value += vars.at(take());
          while (tok == "+" || tok == "-" || tok == "*") {
            auto op = take();
            c.value += "%{" + to_string(number(take())) + "}%" + op;
          }
          c.value += "%d";
        } else
          c.value += to_string(number(take()));
      }
    } while (call && eat(","));
    if (call)
      need(")");
    return c;
  }
  void body(Profile &p, string prefix, int depth) {
    check(depth < 32);
    need("{");
    while (!eat("}")) {
      if (eat("use")) {
        auto name = id();
        check(traits.contains(name), "unknown trait " + name);
        for (auto &[k, v] : traits.at(name)) {
          charge(prefix + k, v);
          p[prefix + k] = v;
          check(p.size() <= 8192);
        }
        need(";");
        continue;
      }
      if (eat("cancel")) {
        p.erase(prefix + id());
        need(";");
        continue;
      }
      auto key = prefix + id();
      if (tok == "{")
        body(p, key + ".", depth + 1);
      else {
        p[key] = value();
        charge(key, p.at(key));
        need(";");
      }
      check(p.size() <= 8192);
    }
  }

public:
  DB compile(string_view s) {
    src = s;
    DB d;
    try {
      next();
      while (!tok.empty()) {
        bool trait = eat("trait");
        if (!trait)
          need("terminal");
        auto name = id();
        auto &table = trait ? traits : d;
        check(!table.contains(name) && table.size() < 1024,
              "duplicate or excessive declarations");
        Profile p;
        body(p, "", 0);
        table[name] = move(p);
      }
      check(!d.empty(), "no terminals");
      return d;
    } catch (exception &e) {
      throw runtime_error("line " + to_string(line) + " " + e.what());
    }
  }
};
inline DB load(string path) {
  auto data = readfile(path);
  return data.starts_with("TDB1") ? unpack(data) : Compiler{}.compile(data);
}
inline const map<string, string> aliases = {
    {"cup", "cursor.move"},        {"clear", "screen.clear"},
    {"el", "screen.clear_eol"},    {"smcup", "screen.alt_enter"},
    {"rmcup", "screen.alt_leave"}, {"setaf", "style.fg"},
    {"setab", "style.bg"},         {"kcuu1", "keyboard.up"},
    {"civis", "cursor.hide"},      {"cnorm", "cursor.show"},
    {"sgr0", "style.reset"},       {"colors", "display.colors"},
    {"bold", "style.bold"},        {"kcud1", "keyboard.down"},
    {"kcuf1", "keyboard.right"},   {"kcub1", "keyboard.left"}};
inline Profile import_ti(const terminfo::Entry &e) {
  Profile p;
  auto names = terminfo::detail::bool_names;
  while (!names.empty()) {
    string k(terminfo::detail::next_name(names));
    if (e.flag(k))
      p[k] = {"bool", "true", "terminfo"};
  }
  names = terminfo::detail::num_names;
  while (!names.empty()) {
    string k(terminfo::detail::next_name(names));
    if (auto n = e.num(k))
      p[k] = {"num", to_string(*n), "terminfo"};
  }
  names = terminfo::detail::str_names;
  while (!names.empty()) {
    string k(terminfo::detail::next_name(names));
    if (auto v = e.str(k))
      p[k] = {"ti", string(*v), "terminfo"};
  }
  for (auto &[k, v] : e.extended_flags)
    p[k] = {"bool", v ? "true" : "false", "terminfo"};
  for (auto &[k, v] : e.extended_numbers)
    p[k] = {"num", to_string(v), "terminfo"};
  for (auto &[k, v] : e.extended_strings)
    if (v)
      p[k] = {"ti", *v, "terminfo"};
  for (auto &[k, a] : aliases)
    if (p.contains(k))
      p[a] = p.at(k);
  return p;
}
inline Profile import_tc(string_view text) {
  auto r = termcap::load_from(text);
  check(bool(r), "bad termcap");
  auto &e = r.value();
  Profile p;
  for (auto &[k, v] : e.flags)
    p[k] = {"bool", v ? "true" : "false", "termcap"};
  for (auto &[k, v] : e.numbers)
    p[k] = {"num", to_string(v), "termcap"};
  for (auto &[k, v] : e.strings)
    p[k] = {"tc", v, "termcap"};
  for (auto &[k, a] : aliases)
    if (auto v = e.str(k))
      p[a] = {"tc", string(*v), "termcap"};
  return p;
}
} // namespace ts
