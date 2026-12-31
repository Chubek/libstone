#pragma once
#include <libevt/frooty.hpp>
namespace libevt::frooty {
enum class ScriptLanguage { ccamr, lazuli, xtl };
using Publish=std::function<void(const Event&,std::string_view)>;
bool script_available(ScriptLanguage) noexcept;
// A fresh Extens1bl session per event; register immutable event facts and
// buffer published strings until successful script completion. Native VM
// callback quotas do not bound pure interpreter loops: trusted scripts only.
Handler script_handler(ScriptLanguage,std::string source,Publish publish);
}
