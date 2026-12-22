#include "xtl.h"
#include <stdio.h>
#include <string.h>

static int check(Xtl_Interp *ip, const char *script, const char *expected) {
    int rc = Xtl_Eval(ip, script);
    const char *got = Xtl_GetStringResult(ip);
    if (rc != XTL_OK || strcmp(got, expected) != 0) {
        fprintf(stderr, "FAIL: %s => rc=%d got '%s' expected '%s'\n", script, rc, got, expected);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    Xtl_Interp *ip = Xtl_CreateInterp();
    if (!ip) return 2;
    char script[2048];
    snprintf(script, sizeof(script),
             "set h [ffi_load {%s}]; "
             "set f [ffi_symbol $h xtl_ffi_add]; "
             "set r [ffi_call i:ii $f 19 23]; "
             "ffi_unload $h; set r",
             argv[1]);
    int fails = check(ip, script, "42");
    snprintf(script, sizeof(script),
             "set h [ffi_load {%s}]; "
             "set f [ffi_symbol $h xtl_ffi_echo]; "
             "set r [ffi_call s:s $f hello]; "
             "ffi_unload $h; set r",
             argv[1]);
    fails += check(ip, script, "hello");
    snprintf(script, sizeof(script),
             "set h [ffi_load {%s}]; set f [ffi_symbol $h xtl_ffi_half]; ffi_call f:f $f 8.0",
             argv[1]);
    fails += check(ip, script, "4.0");
    fails += check(ip, "set f [ffi_symbol $h xtl_ffi_short]; ffi_call h:h $f 41", "42");
    fails += check(ip, "catch {ffi_call h:h $f 999999}", "1");
    fails += check(ip, "set f [ffi_symbol $h xtl_ffi_long]; ffi_call L:L $f 41", "42");
    {
        Xtl_Interp *other = Xtl_CreateInterp();
        if (!other) return 2;
        fails += check(other, "catch {ffi_symbol ffi1 xtl_ffi_add}", "1");
        fails += check(other, "catch {ffi_call i:i 0x1 0}", "1");
        Xtl_DeleteInterp(other);
    }
    fails += check(ip, "ffi_unload $h; catch {ffi_call L:L $f 41}", "1");
    Xtl_DeleteInterp(ip);
    return fails ? 1 : 0;
}
