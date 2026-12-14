#include "tcl.h"
#include <stdio.h>
#include <string.h>

static int failures;

static void CheckEval(Xtl_Interp *ip, const char *script, int code, const char *result) {
    int actualCode = Xtl_Eval(ip, script);
    const char *actual = Xtl_GetStringResult(ip);
    if (actualCode != code || strcmp(actual, result) != 0) {
        fprintf(stderr, "%s\n  expected %d: %s\n  got %d: %s\n",
                script, code, result, actualCode, actual);
        failures++;
    }
}

int main(void) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    if (!ip) return 1;

    CheckEval(ip, "set a \"[set b {]}]\"", XTL_OK, "]");
    CheckEval(ip, "set a [set b \"[set c {a}]\"]", XTL_OK, "a");
    CheckEval(ip, "set a [# ] ignored\n    set b done]", XTL_OK, "done");
    CheckEval(ip, "# ignored \\\nset a wrong\nset a right", XTL_OK, "right");
    CheckEval(ip, "set a path{part}\"\"", XTL_OK, "path{part}\"\"");
    CheckEval(ip, "set a {one\\\n\t two}", XTL_OK, "one two");
    CheckEval(ip, "set a \"one\\\n\t\n two\"", XTL_OK, "one \n two");
    CheckEval(ip, "list left\\\n   right", XTL_OK, "left right");
    CheckEval(ip, "set a \\xFF\\U0001F600\\400", XTL_OK, "\xc3\xbf\xf0\x9f\x98\x80 0");

    CheckEval(ip, "set i key; set arr(key) value; set a $arr([set i])", XTL_OK, "value");
    CheckEval(ip, "set arr(a\\ b) two; set a $arr(a b)", XTL_OK, "two");
    CheckEval(ip, "set arr(\\$i) literal; set a ${arr($i)}", XTL_OK, "literal");
    CheckEval(ip, "set a value; set b $a.foo/$-/$", XTL_OK, "value.foo/$-/$");
    CheckEval(ip, "namespace eval demo {set item yes}; set a $demo:::item", XTL_OK, "yes");

    CheckEval(ip, "list {*} {*}{one {two words}} {*}\"three four\"", XTL_OK,
              "* one {two words} three four");
    CheckEval(ip, "set items {set a value}; {*}$items", XTL_OK, "value");
    CheckEval(ip, "set before 1; {*}{}", XTL_OK, "1");
    CheckEval(ip, "proc unknown args {return $args}; absent a b c d e f g",
              XTL_OK, "absent a b c d e f g");
    CheckEval(ip, "rename unknown {}", XTL_OK, "");

    CheckEval(ip, "set x 0; foreach i {a} {set x [break]; set x 1}; set x", XTL_OK, "0");
    CheckEval(ip, "proc p {} {list before [return done]}; p", XTL_OK, "done");
    CheckEval(ip, "set code [catch {list [return -level 0 -code 7 custom]} msg]; list $code $msg",
              XTL_OK, "7 custom");
    CheckEval(ip, "set a [no_such_command]", XTL_ERROR, "invalid command name \"no_such_command\"");
    CheckEval(ip, "set captured $::errorInfo", XTL_OK,
              "invalid command name \"no_such_command\"\n    while executing\n\"no_such_command\""
              "\n    invoked from within\n\"set a [no_such_command]\"");
    CheckEval(ip, "set a [set no_such_var]", XTL_ERROR, "can't read \"no_such_var\": no such variable");
    CheckEval(ip, "set a ${missing", XTL_ERROR, "missing close-brace for variable name");
    CheckEval(ip, "list $arr(missing", XTL_ERROR, "missing )");
    CheckEval(ip, "list [missing", XTL_ERROR, "missing close-bracket");
    CheckEval(ip, "set a \"missing", XTL_ERROR, "missing \"");
    CheckEval(ip, "set a \"value\"extra", XTL_ERROR, "extra characters after close-quote");
    CheckEval(ip, "set a {value}extra", XTL_ERROR, "extra characters after close-brace");
    CheckEval(ip, "set first done;\n\nset a {missing", XTL_ERROR, "missing close-brace");
    if (Xtl_GetErrorLine(ip) != 3) {
        fprintf(stderr, "expected syntax error on line 3, got %d\n", Xtl_GetErrorLine(ip));
        failures++;
    }
    CheckEval(ip, "set first", XTL_OK, "done");
    CheckEval(ip, "# no commands", XTL_OK, "");

    CheckEval(ip, "set i key; set arr(key) value; subst -nocommands {[set i key] $arr([set i])}",
              XTL_OK, "[set i key] value");
    CheckEval(ip, "subst -variables {$i\\n [set i]}", XTL_OK, "key\\n [set i]");
    CheckEval(ip, "subst {a[continue]b[return c]d[break]e}", XTL_OK, "abcd");
    CheckEval(ip, "subst {a[break; bad}", XTL_OK, "a");
    CheckEval(ip, "subst {[set before done; bad}", XTL_ERROR, "missing close-bracket");
    CheckEval(ip, "set before", XTL_OK, "done");

    if (Tcl_CommandComplete("list \\\n") || !Tcl_CommandComplete("list \\\n ") ||
        Tcl_CommandComplete("list [set a {]}") || !Tcl_CommandComplete("list {a}junk")) {
        fprintf(stderr, "incorrect command completeness\n");
        failures++;
    }

    Tcl_Obj *input = Tcl_NewStringObj("a[break]b", -1);
    if (!input) return 1;
    Tcl_IncrRefCount(input);
    Tcl_Obj *output = Tcl_SubstObj(ip, input, TCL_SUBST_COMMANDS);
    if (!output || strcmp(Tcl_GetString(output), "a") != 0) {
        fprintf(stderr, "Tcl_SubstObj did not stop at break\n");
        failures++;
    }
    Tcl_DecrRefCount(input);

    char name[2049], script[4200];
    memset(name, 'x', sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';
    snprintf(script, sizeof(script), "set %s long; set a $%s", name, name);
    CheckEval(ip, script, XTL_OK, "long");

    Xtl_DeleteInterp(ip);
    return failures ? 1 : 0;
}
