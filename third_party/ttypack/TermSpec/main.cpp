#include "runtime.hpp"
#include <chrono>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
using namespace ts;
string quote(string_view s) {
  string o = "\"";
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') {
      o += '\\';
      o += c;
    } else if (c < 32 || c >= 127) {
      char b[8];
      snprintf(b, sizeof b, "\\u%04x", c);
      o += b;
    } else
      o += c;
  }
  return o + '"';
}
void show(const Profile &p) {
  cout << "{";
  bool first = true;
  for (auto &[k, c] : p) {
    if (!first)
      cout << ",";
    first = false;
    cout << "\n  " << quote(k) << ": {\"type\":" << quote(c.type)
         << ",\"value\":" << quote(c.value) << ",\"source\":" << quote(c.origin)
         << ",\"args\":" << quote(c.args) << "}";
  }
  cout << "\n}\n";
}
void save(string path, const DB &d) {
  auto bytes = pack(d);
  check(unpack(bytes) == d);
  ofstream f(path, ios::binary);
  f << bytes;
  f.close();
  check(bool(f), "write failed");
}
struct Raw {
  termios old{};
  Raw() {
    char in[4096], out[4096];
    check(!ttyname_r(0, in, sizeof in) && !ttyname_r(1, out, sizeof out) &&
              string_view(in) == out && tcgetattr(0, &old) == 0,
          "need same interactive tty");
    auto mode = old;
    cfmakeraw(&mode);
    check(tcsetattr(0, TCSANOW, &mode) == 0);
  }
  ~Raw() { tcsetattr(0, TCSANOW, &old); }
};
void probe(Profile &p, int ms) {
  check(ms >= 0 && ms <= 5000);
  Raw raw;
  cout << caps::request() << "\033[?u" << flush;
  auto end = chrono::steady_clock::now() + chrono::milliseconds(ms);
  Decoder dec;
  for (;;) {
    auto left = chrono::duration_cast<chrono::milliseconds>(
                    end - chrono::steady_clock::now())
                    .count();
    pollfd fd{0, POLLIN, 0};
    if (left <= 0 || poll(&fd, 1, left) <= 0)
      break;
    char buf[4096];
    auto n = read(0, buf, sizeof buf);
    if (n <= 0)
      break;
    dec.feed(
        p, {buf, size_t(n)}, false, [](void *, const ts_event *) {}, nullptr);
  }
}
void export_ti(const string &name, const Profile &p) {
  check(
      name.find_first_not_of(
          "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") ==
      string::npos);
  cout << name << "|TermSpec export,\n";
  set<string> done;
  for (auto &[k, c] : p) {
    string key = k;
    for (auto &[old, a] : aliases)
      if (a == k)
        key = old;
    if (key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUV"
                              "WXYZ0123456789_") != string::npos ||
        c.type == "tc" || c.type == "str" ||
        (c.type == "bool" && c.value != "true") || !done.insert(key).second)
      continue;
    cout << "\t" << key;
    if (c.type == "num")
      cout << '#' << c.value;
    else if (c.type != "bool") {
      cout << '=';
      for (unsigned char b : c.value)
        if (b <= 32 || b >= 127 || b == ',' || b == '\\' || b == '^') {
          char buf[6];
          snprintf(buf, sizeof buf, "\\%03o", b);
          cout << buf;
        } else
          cout << b;
    }
    cout << ",\n";
  }
}
int main(int argc, char **argv) try {
  vector<string> a(argv + 1, argv + argc);
  string cmd = filesystem::path(argv[0]).filename();
  if (cmd == "termspec") {
    if (a.empty() || a[0] == "--help") {
      cout << "termspec compile SOURCE OUTPUT | lint SOURCE | dump DB | import "
              "TERM OUTPUT | termcap FILE NAME OUTPUT | trace | width TEXT\n"
              "termspec info|probe|put|export|diff [-d FILE] [-t TERM] [KEY "
              "ARGS... | OTHER_TERM]\n";
      return 0;
    }
    cmd = a.front();
    a.erase(a.begin());
  } else
    cmd.erase(0, 2);
  string file, name = env("TERM");
  int timeout = 150;
  auto pop = [&]() {
    check(!a.empty(), "missing argument");
    auto v = a.front();
    a.erase(a.begin());
    return v;
  };
  while (!a.empty() && a[0].starts_with("-")) {
    auto opt = pop();
    if (opt == "-d")
      file = pop();
    else if (opt == "-t")
      name = pop();
    else if (opt == "--timeout")
      timeout = number(pop());
    else
      check(opt == "--json", "bad option");
  }
  if (cmd == "c" || cmd == "compile" || cmd == "lint" || cmd == "dump") {
    auto d = load(pop());
    if (cmd == "dump") {
      for (auto &[k, p] : d) {
        cout << k << "\n";
        show(p);
      }
    } else if (cmd != "lint") {
      if (!a.empty() && a[0] == "-o")
        pop();
      save(pop(), d);
    } else
      check(unpack(pack(d)) == d);
  } else if (cmd == "import") {
    auto key = pop();
    auto v = filesystem::exists(key) ? terminfo::load_from(readfile(key))
                                     : terminfo::load(key);
    check(bool(v), "invalid terminfo");
    save(pop(), {{filesystem::path(key).filename(), import_ti(v.value())}});
  } else if (cmd == "termcap") {
    auto p = import_tc(readfile(pop()));
    auto n = pop();
    save(pop(), {{n, p}});
  } else if (cmd == "width") {
    auto s = pop();
    cout << ts_width(s.data(), s.size()) << "\n";
  } else if (cmd == "trace") {
    Decoder decoder;
    Profile p;
    char b[4096];
    auto fn = [](void *, const ts_event *e) {
      cout << "{\"kind\":" << e->kind << ",\"code\":" << e->code
           << ",\"mods\":" << e->modifiers << ",\"action\":" << e->action
           << ",\"x\":" << e->x << ",\"y\":" << e->y
           << ",\"data\":" << quote({e->data, e->size}) << "}\n";
    };
    while (cin.read(b, sizeof b) || cin.gcount())
      decoder.feed(p, {b, size_t(cin.gcount())}, false, fn, nullptr);
    decoder.feed(p, "", true, fn, nullptr);
  } else {
    auto p = resolve(file, name);
    if (cmd == "info" || cmd == "probe") {
      if (cmd == "probe")
        probe(p, timeout);
      if (!a.empty()) {
        auto k = pop();
        show({{k, p.at(k)}});
      } else
        show(p);
    } else if (cmd == "export")
      export_ti(name, p);
    else if (cmd == "diff") {
      auto other = resolve(file, pop());
      for (auto &[k, c] : p)
        if (!other.contains(k) || other.at(k) != c)
          cout << "- " << k << " " << quote(c.value) << "\n";
      for (auto &[k, c] : other)
        if (!p.contains(k) || p.at(k) != c)
          cout << "+ " << k << " " << quote(c.value) << "\n";
    } else if (cmd == "put" || cmd == "vm") {
      auto k = pop();
      check(p.contains(k), "unknown operation " + k);
      vector<int> args;
      for (auto &v : a)
        args.push_back(number(v));
      a.clear();
      auto out = p.at(k).encode(args);
      cout << (cmd == "vm" ? quote(out) + "\n" : out);
    } else
      throw runtime_error("unknown command " + cmd);
  }
  check(a.empty(), "extra arguments");
  return cout ? 0 : 1;
} catch (exception &e) {
  cerr << "termspec: " << e.what() << "\n";
  return 1;
}
