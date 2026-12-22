#include "runtime.hpp"
#include <TTyTk/TTyTk-ClipboardTools.hpp>
#include <TTyTk/TTyTk-OSCTools.hpp>
using namespace ts;
struct ts_session {
  Profile p;
  ts_sink sink;
  void *user;
  Decoder decoder{};
  map<string, pair<ts_encoder, void *>> plugins{};
  vector<string> undo{};
  int send(string_view s) { return sink(user, s.data(), s.size()); }
};
static thread_local string error_text;
#define FAIL(x)                                                                \
  catch (const exception &e) {                                                 \
    error_text = e.what();                                                     \
    return x;                                                                  \
  }
const char *ts_error() { return error_text.c_str(); }
ts_session *ts_open(const char *f, const char *n, ts_sink sink, void *u) try {
  check(sink);
  return new ts_session{resolve(f ? f : "", n ? n : ""), sink, u};
}
FAIL(nullptr)
void ts_close(ts_session *t) {
  if (t) {
    for (auto i = t->undo.rbegin(); i != t->undo.rend(); i++)
      t->send(*i);
    delete t;
  }
}
const char *ts_get(ts_session *t, const char *k, const char **s) try {
  check(t && k);
  auto &v = t->p.at(k);
  if (s)
    *s = v.origin.c_str();
  return v.value.c_str();
}
FAIL(nullptr)
int ts_override(ts_session *t, const char *k, int v) try {
  check(t && k);
  t->p[k] = {"bool", v < 0 ? "unknown" : v ? "true" : "false", "override"};
  return 0;
}
FAIL(-1)
int ts_register(ts_session *t, const char *k, ts_encoder f, void *u) try {
  check(t && k && f);
  t->plugins[k] = {f, u};
  return 0;
}
FAIL(-1)
int ts_emit(ts_session *t, const char *k, const int *a, size_t n) try {
  check(t && k && n <= 9 && (!n || a));
  if (t->plugins.contains(k)) {
    auto [f, u] = t->plugins.at(k);
    return f(u, a, n, t->sink, t->user);
  }
  static const map<string, string> modes = {
      {"cursor.hide", "cursor.show"},
      {"screen.alt_enter", "screen.alt_leave"},
      {"paste.enable", "paste.disable"},
      {"mouse.enable", "mouse.disable"},
      {"focus.enable", "focus.disable"},
      {"keyboard.enable", "keyboard.disable"},
      {"screen.begin", "screen.end"}};
  vector<int> args;
  if (n)
    args.assign(a, a + n);
  auto out = t->p.at(k).encode(args);
  string undo;
  if (modes.contains(k) && t->p.contains(modes.at(k)))
    undo = t->p.at(modes.at(k)).encode({});
  if (t->send(out))
    return -1;
  if (!undo.empty())
    t->undo.push_back(undo);
  else if (auto i = find(t->undo.rbegin(), t->undo.rend(), out);
           i != t->undo.rend())
    t->undo.erase(next(i).base());
  return 0;
}
FAIL(-1)

static void safe_text(string_view s) {
  for (size_t i = 0; i < s.size();) {
    auto scalar = ttytk::detail::decode_utf8_scalar(s, i);
    check(scalar.valid && scalar.value >= 32 &&
              (scalar.value < 127 || scalar.value > 159),
          "invalid text or control character");
    i += scalar.length;
  }
}
int ts_link(ts_session *t, const char *url, const char *label) try {
  check(t && url && label);
  safe_text(url);
  safe_text(label);
  if (!t->p.contains("hyperlink.osc8") ||
      t->p.at("hyperlink.osc8").value != "true")
    return t->send(label);
  return t->send(osc::hyperlink(url, label));
}
FAIL(-1)
int ts_clipboard_write(ts_session *t, const char *data, size_t n) try {
  check(t && data && n <= 65536);
  check(t->p.contains("clipboard.write") &&
            t->p.at("clipboard.write").origin == "override" &&
            t->p.at("clipboard.write").value == "true",
        "clipboard disabled");
  return t->send(clipboard::set_osc52({data, n}));
}
FAIL(-1)
int ts_text(ts_session *t, const char *s, size_t n) try {
  check(t && s);
  safe_text({s, n});
  return t->send({s, n});
}
FAIL(-1)
int ts_width(const char *s, size_t n) try {
  check(s && n <= 1048576);
  int w = 0;
  for (auto g : grapheme::segment({s, n}))
    w += charwidth::of_grapheme(g);
  return w;
}
FAIL(-1)
int ts_image(ts_session *t, const unsigned char *v, unsigned w,
             unsigned h) try {
  check(t);
  return t->send(image_seq(t->p, v, w, h));
}
FAIL(-1)
int ts_feed(ts_session *t, const char *s, size_t n, int finish, ts_listener cb,
            void *u) try {
  check(t && s && cb && n <= 1048576);
  t->decoder.feed(t->p, {s, n}, finish, cb, u);
  return 0;
}
FAIL(-1)
int ts_probe(ts_session *t) try {
  check(t);
  return t->send(string(caps::request()) + "\033[?u");
}
FAIL(-1)
int ts_resize(ts_session *t, unsigned x, unsigned y, ts_listener cb,
              void *u) try {
  check(t && cb);
  ts_event e{};
  e.kind = TS_RESIZE;
  e.x = x;
  e.y = y;
  cb(u, &e);
  return 0;
}
FAIL(-1)
