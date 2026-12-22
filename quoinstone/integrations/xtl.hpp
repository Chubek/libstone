#pragma once

#include <xtl.h>

#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace domtex::integrations {

struct XtlResult {
    int status;
    std::string text;
};

// Xtl exposes filesystem and other host facilities: trusted scripts only.
class Xtl {
public:
    Xtl() : interp_(Xtl_CreateInterp()) {
        if (!interp_) throw std::runtime_error("could not create Xtl interpreter");
    }
    ~Xtl() { Xtl_DeleteInterp(interp_); }
    Xtl(const Xtl&) = delete;
    Xtl& operator=(const Xtl&) = delete;

    XtlResult eval(std::string_view source) {
        if (source.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
            throw std::length_error("Xtl script too large");
        const char* data = source.empty() ? "" : source.data();
        int status = Xtl_EvalEx(interp_, data, static_cast<int>(source.size()), 0);
        int length = 0;
        const char* text = Xtl_GetStringFromObj(Xtl_GetObjResult(interp_), &length);
        return {status, text ? std::string(text, static_cast<std::size_t>(length)) : std::string()};
    }

    Xtl_Interp* native_handle() noexcept { return interp_; }

private:
    Xtl_Interp* interp_;
};

} // namespace domtex::integrations
