#pragma once

#include "lua_check.hpp"
#include <tcl.h>

namespace mlvm::interop {
inline int xtl_check_lua(ClientData, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[]) {
    if (objc != 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "source");
        return TCL_ERROR;
    }
    Tcl_Size length = 0;
    const char *source = Tcl_GetStringFromObj(objv[1], &length);
    try {
        check_lua(std::string_view(source, static_cast<std::size_t>(length)));
        Tcl_SetObjResult(interp, Tcl_NewBooleanObj(1));
        return TCL_OK;
    } catch (const std::exception& e) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj(e.what(), -1));
        return TCL_ERROR;
    }
}

// Install into a caller-owned Xtl interpreter; do not replace an existing command.
inline bool install_xtl(Tcl_Interp *interp) {
    if (!interp || Tcl_FindCommand(interp, "mlvm_check_lua", nullptr, 0)) return false;
    return Tcl_CreateObjCommand(interp, "mlvm_check_lua", xtl_check_lua, nullptr, nullptr) != nullptr;
}
}
