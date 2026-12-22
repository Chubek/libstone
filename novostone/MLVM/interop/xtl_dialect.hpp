#pragma once

#include "script_dialect.hpp"

#include <tcl.h>

namespace mlvm::interop {
namespace script_detail {

struct TclDialectReader {
    using Value = Tcl_Obj*;

    static std::string_view string_view(Value value) {
        Tcl_Size length = 0;
        const char* text = Tcl_GetStringFromObj(value, &length);
        if (!text) throw std::bad_alloc();
        return {text, static_cast<std::size_t>(length)};
    }

    static std::string text(Value value, std::string_view path) {
        const auto text = string_view(value);
        // Tcl's modified UTF-8 represents U+0000 as C0 80.
        if (text.find("\xc0\x80") != text.npos) invalid(path, "string contains NUL");
        return checked_text(text, path);
    }

    static std::size_t count(Value value, std::string_view path) {
        Tcl_WideInt integer = 0;
        if (Tcl_GetWideIntFromObj(nullptr, value, &integer) != TCL_OK)
            invalid(path, "expected a Tcl wide integer");
        return checked_count(integer, path);
    }

    template <typename Accept>
    static void fields(Value input, std::string_view path, Accept accept) {
        struct Search {
            Tcl_DictSearch state{};
            ~Search() { Tcl_DictObjDone(&state); }
        } search;
        Value key, value;
        int done = 0;
        if (Tcl_DictObjFirst(nullptr, input, &search.state, &key, &value, &done) != TCL_OK)
            invalid(path, "expected a Tcl dictionary");
        for (; !done; Tcl_DictObjNext(&search.state, &key, &value, &done))
            accept(text(key, path), value);
    }

    template <typename Accept>
    static void list(Value input, std::string_view path, Accept accept) {
        Tcl_Size length = 0;
        Tcl_Obj** elements = nullptr;
        if (Tcl_ListObjGetElements(nullptr, input, &length, &elements) != TCL_OK)
            invalid(path, "expected a Tcl list");
        for (Tcl_Size index = 0; index < length; ++index)
            accept(elements[index], static_cast<std::size_t>(index));
    }
};
} // namespace script_detail

// Evaluate Tcl source in the caller's Xtl interpreter and copy its result.
// The result must be a dialect dictionary with a namespace and an operation
// list. The interpreter retains its result and any script-created state.
// Pass the returned schema to dialect::Registry::add.
inline dialect::DialectSchema load_xtl_dialect(Tcl_Interp* interp, std::string_view source) {
    if (!interp) script_detail::invalid("Tcl source", "expected an Xtl interpreter");
    if (source.find('\0') != source.npos)
        script_detail::invalid("Tcl source", "contains NUL");
    if (source.size() > TCL_SIZE_MAX) script_detail::invalid("Tcl source", "too long");
    const char* text = source.empty() ? "" : source.data();
    if (Tcl_EvalEx(interp, text, static_cast<Tcl_Size>(source.size()), 0) != TCL_OK)
        throw std::runtime_error(std::string(script_detail::TclDialectReader::string_view(
            Tcl_GetObjResult(interp))));
    return script_detail::read_dialect(script_detail::TclDialectReader{}, Tcl_GetObjResult(interp));
}

} // namespace mlvm::interop
