/* test_differential.c - Xtl vs reference Tcl.
 *
 * Runs the same script against `tclsh` (`TCLSH` selects the binary)
 * and this implementation, then
 * compares the completion class (ok vs error) and the result string.
 * Scripts are confined to the implemented subset (docs/compatibility.md);
 * error *messages* are not compared, only the completion class.
 *
 * Each case is a child `tclsh` invocation over a pipe (no sandbox needed:
 * scripts are pure computation). Skips cleanly when no tclsh is found.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xtl.h"

static int g_failures = 0;
static int g_skipped = 0;

#define CHECK(cond, label)                                              \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("FAIL: %s (line %d)\n", label, __LINE__);             \
            g_failures++;                                               \
        }                                                               \
    } while (0)

static const char *g_cases[] = {
    "set a 42; set a",
    "expr 1+2*3",
    "expr {(20+2)*2}",
    "expr {2**3**2 + (1 << 10) + 0b11 + 0o10 + 0x10}",
    "namespace eval lexer {variable item 8}; set a_1 z; "
        "list \"$lexer:::item:\" \"$a_1:\" \"$\" [expr {2**3 > 4 && {a{b\\}c}d} eq {a{b\\}c}d}}]",
    "expr {2**100 + 1}",
    "list [expr {-57 / 10}] [expr {-57 % 10}] [expr {57 % -10}] [expr {-7 >> 2}]",
    "expr {4*[expr {1 + [expr {5 / 2.0}]}] + 0.125}",
    "set seen 0; list [expr {0 && [incr seen]}] [expr {1 || $undefined}] "
        "[expr {0 ? (1 / 0) : {short circuit}}] $seen",
    "set key x; set a(x) 2; list [expr {$a($key) == \"2.0\"}] "
        "[expr {$a($key) eq \"2.0\"}] [expr {{two words} in {one {two words}}}]",
    "proc ::tcl::mathfunc::twice {x} {expr {2 * $x}}; "
        "list [expr {twice(sqrt(2.25))}] [expr {entier(-1.75)}]",
    "set x 10; if {$x > 5} {set y yes} else {set y no}; set y",
    "set i 0; while {$i < 5} {set i [expr {$i+1}]}; set i",
    "proc add {a b} {expr $a+$b}; add 20 22",
    "proc fact {n} {if {$n <= 1} {return 1}; expr {$n * [fact [expr {$n-1}]]}}; fact 5",
    "set sum 0; foreach i {1 2 3 4} {set sum [expr $sum+$i]}; set sum",
    "set s hello; string length $s",
    "list a b c",
    "set t 0; for {set i 0} {$i < 3} {incr i} {set t [expr {$t+$i}]}; set t",
    "catch {set a} msg; set msg",
    "set v 7; trace add variable v write logger; proc logger {args} {}; set v 8",
    "rename expr math; math 1+2",
    "set d [dict create a 1 b 2]; dict get $d b",
    "set d [dict create a 1]; dict set d c 3; dict get $d c",
    "set d [dict create a 1 b 2]; dict size $d",
    "set d [dict create a 1 b 2]; dict keys $d",
    "dict exists {a 1} a",
    "set d [dict create a 1 b 2]; dict unset d a; set d",
    "set d [dict create]; dict append d n x; dict append d n y; dict get $d n",
    "set d [dict create]; dict set d k1 k2 deep; dict get $d k1 k2",
    "set q 1; info exists q",
    "info exists no_such_var_xyz_abc",
    "set a(index) value; list [info exists a] [info exists a(index)] [info exists a(absent)]",
    "namespace eval demo {proc test {} {}; variable declared; list [info commands *test*] [info procs ::demo::*] [info vars ::demo::*]}",
    "proc show {arg} {global elsewhere; list [lsort [info vars]] [info locals]}; show hello",
    "list [info complete {set x 1}] [info complete \"set x \\{\"]",
    "incr missing 0x10; incr missing -2",
    "set value 9223372036854775807; incr value",
    "set value A; append value { B} {}; append value",
    "proc noRead {args} {error read}; set a 1; trace add variable a read noRead; list [incr a] [append a x] [catch {set a}]",
    "set a key; set t($a) val; unset -nocomplain absent; set t(key)",
    "proc rewrite {name key op} {upvar 1 $name value; set value traced}; trace add variable x write rewrite; set x initial",
    "eval {   } {expr {6 * 7}}",
    "regexp -expanded -inline {***=a #.[]} {before a #.[] after}",
    "regexp -line -start 2 -inline {^b} \"a\\nb\"",
    "regexp -indices -inline -start 8 {$} abc",
    "regexp {\\u3a9\\U1f600\\x21} {Ω😀!}",
    "list [regsub -all {} abc X] [regsub -all {()} abc X]",
    "regexp -inline -indices {a|aa} baa",
    "regexp -start 1 -all -indices -inline {[A-C0-9]+|z} {éz😀BC07}",
    "regsub -all {[ab]+|x} {λabxλa} {<&\\1>}",
    "llength [regexp -all -inline {a|a+b} [string repeat a 100]]",
    "regexp -inline -indices {(a|aa)(a*)} aa",
    "regexp -inline -indices {(a+?)(a+)|x} aaaa",
    "list [regexp -inline {a+?a*} aaaa] [regexp -inline {a+a*?} aaaa]",
    "list [regexp -inline {a{1,1}?a+} aaaa] [regexp -inline {a{1}?a+} aaaa]",
    "regexp -inline {(a|aa)\\1} aaaa",
    "regsub -all {(a|aa)} baacaa {<&:\\1>}",
#ifndef _WIN32
    "list [unicode tonfc \"e\\u0301\"] [unicode tonfd é] [unicode tonfkc ﬁ] [unicode tonfkd \"\\u212B\"]",
    "list [unicode tonfkc -pro replace ①] [catch {unicode tonfc -profile tcl8 a} msg] $msg",
#endif
    NULL,
};

/* Cases where only the completion class is compared (result formatting
 * legitimately differs, e.g. error texts). */
static const char *g_class_only[] = {
    "set nosuchvar_xyz",
    "expr {1/0}",
    "expr {1 || (2+)}",
    "set identifier 4; expr {identifier + 2}",
    "nosuchcommand_xyz",
    "proc p {a} {expr $a}; p 1 2 3",
    "dict get {a 1} missing",
    "dict create a",
    "dict get {a} x",
    NULL,
};

static const char *tclsh_bin(void) {
    const char *env = getenv("TCLSH");
    if (env && *env) return env;
#ifdef XTL_TEST_TCLSH
    return XTL_TEST_TCLSH;
#else
    return "tclsh";
#endif
}

static int have_tclsh(void) {
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "printf 'exit 0\\n' | \"%s\" >/dev/null 2>&1",
             tclsh_bin());
    return system(cmd) == 0;
}

/* Run one script under tclsh; returns the completion class + result. */
static int run_ref(const char *script, int *rc_class, char *result,
                   size_t resultn) {
    char *quoted;
    char cmd[8192];
    FILE *fp;
    size_t i, n = 0;
    /* Quote the script for sh: wrap in single quotes, escaping inner ones. */
    quoted = (char *)malloc(strlen(script) * 4 + 64);
    if (!quoted) return -1;
    for (i = 0; script[i] && n + 8 < strlen(script) * 4 + 64; i++) {
        if (script[i] == '\'') {
            memcpy(quoted + n, "'\\''", 4);
            n += 4;
        } else {
            quoted[n++] = script[i];
        }
    }
    quoted[n] = '\0';
    /* Print a marker + code + result so completion is machine-readable:
     * `puts "RC=$rc|$result"` would mangle newlines; scripts here are
     * single-line valued, so one line is enough. */
    snprintf(cmd, sizeof(cmd),
             "printf '%%s\\n' 'if {[catch {%s} r]} {puts \"ERR:$r\"} else {puts "
             "\"OK:$r\"}' | \"%s\" 2>&1",
             quoted, tclsh_bin());
    free(quoted);
    fp = popen(cmd, "r");
    if (!fp) return -1;
    if (!fgets(result, (int)resultn, fp)) {
        pclose(fp);
        return -1;
    }
    pclose(fp);
    result[strcspn(result, "\r\n")] = '\0';
    if (strncmp(result, "OK:", 3) == 0) {
        *rc_class = 0;
        memmove(result, result + 3, strlen(result + 3) + 1);
    } else if (strncmp(result, "ERR:", 4) == 0) {
        *rc_class = 1;
        memmove(result, result + 4, strlen(result + 4) + 1);
    } else {
        return -1;
    }
    return 0;
}

static void check_case(const char *script, int compare_value) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    int mine_ok = Xtl_Eval(ip, script) == XTL_OK;
    char mine[4096];
    int ref_class = -1;
    char ref[4096];
    char label[512];
    snprintf(mine, sizeof(mine), "%s", Xtl_GetStringResult(ip));
    if (run_ref(script, &ref_class, ref, sizeof(ref)) != 0) {
        printf("FAIL: harness error: %s\n", script);
        g_failures++;
        Xtl_DeleteInterp(ip);
        return;
    }
    snprintf(label, sizeof(label), "class: %s", script);
    CHECK((mine_ok ? 0 : 1) == ref_class, label);
    if (compare_value && mine_ok && ref_class == 0) {
        snprintf(label, sizeof(label), "value: %s", script);
        CHECK(strcmp(mine, ref) == 0, label);
        if (strcmp(mine, ref) != 0) {
            printf("  mine='%s' ref='%s'\n", mine, ref);
        }
    }
    Xtl_DeleteInterp(ip);
}

int main(void) {
    int i;
    if (!have_tclsh()) {
        printf("SKIP: no tclsh found (set TCLSH)\n");
        return 77;
    }
    char version[512], patchlevel[80] = {0};
    snprintf(version, sizeof(version), "printf 'puts [info patchlevel]\\n' | \"%s\"", tclsh_bin());
    FILE *probe = popen(version, "r");
    if (!probe) return 77;
    int read_ok = fgets(patchlevel, sizeof(patchlevel), probe) != NULL;
    int status = pclose(probe), major = 0, minor = 0;
    if (!read_ok || status != 0 || sscanf(patchlevel, "%d.%d", &major, &minor) != 2 ||
        major < 9 || (major == 9 && minor < 1)) {
        printf("SKIP: Tcl 9.1 reference required; got %s", patchlevel);
        return 77;
    }
    printf("reference (%s): %s", tclsh_bin(), patchlevel);
    for (i = 0; g_cases[i]; i++) check_case(g_cases[i], 1);
    for (i = 0; g_class_only[i]; i++) check_case(g_class_only[i], 0);
    (void)g_skipped;
    if (g_failures == 0) {
        printf("all differential tests passed\n");
        return 0;
    }
    printf("%d differential test(s) failed\n", g_failures);
    return 1;
}
