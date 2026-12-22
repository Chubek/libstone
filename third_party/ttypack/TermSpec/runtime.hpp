#pragma once
#include "profile.hpp"
#include "termspec.h"
#include <TTyTk/TTyTk-CapTools.hpp>
#include <TTyTk/TTyTk-CharWidth.hpp>
#include <TTyTk/TTyTk-Grampheme.hpp>
#include <TTyTk/TTyTk-ImageProto.hpp>
#include <TTyTk/TTyTk-InputProto.hpp>
namespace ts {
inline string env(const char *k) {
  auto v = getenv(k);
  return v ? v : "";
}
inline Profile resolve(string file, string name) {
  if (name.empty())
    name = env("TERM");
  if (file.empty()) {
    file = env("TERMSPEC_DB");
    if (file.empty()) {
      auto path = ttyutils::config::xdg_path("data") / "termspec/default.tdb";
      if (filesystem::exists(path))
        file = path.string();
    }
  }
  Profile p;
  if (!file.empty()) {
    auto db = load(file);
    if (name.empty() && db.size() == 1)
      return db.begin()->second;
    check(db.contains(name), "profile unavailable " + name);
    return db.at(name);
  }
  auto entry = terminfo::load(name);
  check(bool(entry), "cannot load TERM " + name);
  p = import_ti(entry.value());
  auto col = env("COLORTERM");
  if ((col == "truecolor" || col == "24bit") && env("TMUX").empty() &&
      env("STY").empty())
    p["display.truecolor"] = {"bool", "true", "environment"};
  return p;
}
inline void observe(Profile &p, string_view data) {
  auto info = caps::query(data);
  auto yes = [&](string name, bool b) {
    if (b && (!p.contains(name) || p[name].origin != "override"))
      p[name] = {"bool", "true", "probe"};
  };
  yes("graphics.sixel", info.has_sixel);
  yes("graphics.kitty", info.has_kitty_graphics);
  yes("display.truecolor", info.has_truecolor);
  yes("paste.bracketed", info.has_bracketed_paste);
  yes("keyboard.kitty", data.starts_with("\033[?") && data.ends_with('u'));
}
inline string image_seq(const Profile &p, const unsigned char *rgb, unsigned w,
                        unsigned h) {
  check(rgb && w && h && w <= 4096 && h <= 4096 && w * h <= 1048576);
  vector<color::Rgb> v;
  for (unsigned i = 0; i < w * h * 3; i += 3)
    v.push_back({rgb[i], rgb[i + 1], rgb[i + 2]});
  auto yes = [&](string k) { return p.contains(k) && p.at(k).value == "true"; };
  if (yes("graphics.kitty"))
    return image::Kitty::encode(v, w, h);
  if (yes("graphics.sixel"))
    return image::Sixel::encode(v, w, h);
  if (yes("graphics.iterm2"))
    return image::ITerm2::encode(v, w, h);
  string out;
  for (unsigned i = 0; i < w * h; i++) {
    if (i && i % w == 0)
      out += "\r\n";
    auto a = rgb + 3 * i;
    if (yes("display.truecolor"))
      out += "\033[38;2;" + to_string(a[0]) + ";" + to_string(a[1]) + ";" +
             to_string(a[2]) + "m█";
    else
      out += " .:-=+*#%@"[(a[0] + a[1] + a[2]) * 9 / 765];
  }
  if (yes("display.truecolor"))
    out += "\033[39m";
  return out;
}
class Decoder {
  string pending;
  static size_t frame(string_view s) {
    if (s[0] != '\033') {
      unsigned char b = s[0];
      size_t n = b < 194 ? 1 : b < 224 ? 2 : b < 240 ? 3 : b <= 244 ? 4 : 1;
      for (size_t i = 1; i < min(n, s.size()); i++)
        if ((s[i] & 192) != 128)
          return 1;
      return n <= s.size() ? n : 0;
    }
    if (s.size() < 2)
      return 0;
    if (s.starts_with("\033[200~")) {
      auto end = s.find("\033[201~", 6);
      return end == s.npos ? 0 : end + 6;
    }
    if (s[1] == '[' || s[1] == 'O') {
      for (size_t i = 2; i < s.size(); i++)
        if (s[i] >= 64 && s[i] <= 126)
          return i + 1;
      return 0;
    }
    if (string_view("P]_^X").find(s[1]) != s.npos) {
      for (size_t i = 2; i < s.size(); i++)
        if ((s[i] == 7 && s[1] == ']') || (s[i] == '\\' && s[i - 1] == 27))
          return i + 1;
      return 0;
    }
    return 1;
  }

public:
  void feed(Profile &p, string_view data, bool finish, ts_listener cb,
            void *user) {
    if (pending.size() + data.size() > 1048576) {
      pending.clear();
      throw runtime_error("input overflow");
    }
    pending += data;
    string_view s = pending;
    while (!s.empty()) {
      auto n = frame(s);
      if (!n && !finish)
        break;
      auto bytes = s.substr(0, n ? n : s.size());
      s.remove_prefix(bytes.size());
      ts_event e{};
      e.data = bytes.data();
      e.size = bytes.size();
      auto event = input::decode_seq(bytes);
      if (bytes == "\033[I" || bytes == "\033[O") {
        e.kind = TS_FOCUS;
        e.action = bytes.back() == 'I';
      } else if (event) {
        if (auto k = get_if<input::Key>(&event.value())) {
          e.kind = TS_KEY;
          e.code = k->codepoint;
          e.modifiers = k->modifiers;
          e.action = k->event_type;
        } else if (auto m = get_if<input::Mouse>(&event.value())) {
          e.kind = TS_MOUSE;
          e.x = m->x;
          e.y = m->y;
          e.code = m->button;
          e.modifiers = m->modifiers;
          e.action = m->pressed + 2 * m->motion;
        } else {
          auto &v = get<input::Paste>(event.value()).text;
          e.kind = TS_PASTE;
          e.data = v.data();
          e.size = v.size();
        }
      } else if (bytes.front() != 27)
        e.kind = TS_TEXT;
      else if (bytes.size() > 2 &&
               (bytes[1] == 'P' || bytes[1] == '_' ||
                string_view("cRnyu").find(bytes.back()) != bytes.npos)) {
        e.kind = TS_RESPONSE;
        observe(p, bytes);
      } else
        for (auto &[key, cap] : p)
          if (key.starts_with("keyboard.") && cap.value == bytes) {
            e.kind = TS_KEY;
            e.data = key.data();
            e.size = key.size();
            break;
          }
      cb(user, &e);
    }
    pending.erase(0, pending.size() - s.size());
  }
};
} // namespace ts
