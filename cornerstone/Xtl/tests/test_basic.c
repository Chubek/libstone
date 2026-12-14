#include "xtl.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
int main(void){
    Xtl_Interp *ip=Xtl_CreateInterp();
    int fails=0;
    #define CHECK(script, expected) do{ \
        int status = Xtl_Eval(ip, script); \
        const char *r=Xtl_GetStringResult(ip); \
        if(status != XTL_OK || strcmp(r, expected)!=0){ fprintf(stderr,"FAIL: %s => code %d, got '%s' expected '%s'\n", script, status, r, expected); fails++; } \
    }while(0)
    CHECK("set a 42; set a", "42");
    CHECK("expr 1+2*3", "7");
    CHECK("expr {010 + 0o10 + 1_000 # a Tcl 9 expression comment\n+ 0d2}", "1020");
    CHECK("expr {1__2.5e-1}", "1.25");
    CHECK("list [expr {srand(1)}] [expr {rand()}]",
          "7.826369259425611e-6 0.13153778814316625");
    CHECK("catch {expr {\"[return exprValue]\"}} result options;"
          "list $result [dict get $options -code] [dict get $options -level]",
          "exprValue 0 1");
    CHECK("list a b c", "a b c");
    CHECK("set x 10; if {$x > 5} {set y yes} else {set y no}; set y","yes");
    CHECK("set s hello; string length $s","5");
    CHECK("proc add {a b} {expr $a+$b}; add 3 4","7");
    // command substitution
    CHECK("set a [expr 2+3]; set a","5");
    // foreach
    CHECK("set sum 0; foreach i {1 2 3} {set sum [expr $sum+$i]}; set sum","6");
    // source (evaluates in the caller's scope; fixture written below)
    {
        const char *tmp = getenv("TMPDIR");
        if (!tmp || !*tmp) tmp = "/tmp";
        const char suffix[] = "/xtl-source-XXXXXX";
        char *path = malloc(strlen(tmp) + sizeof(suffix));
        if (path) sprintf(path, "%s%s", tmp, suffix);
        int fd = path ? mkstemp(path) : -1;
        FILE *f = fd >= 0 ? fdopen(fd, "wb") : NULL;
        if (f) {
            fputs("\xef\xbb\xbf" "set sourced_var 41\r\n"
                  "set sourced_script [info script]\r\n"
                  "proc sourced_double {x} { expr {$x * 2} }\r\n"
                  "\032error {source must stop at control-Z}\r\n", f);
            fclose(f);
            Xtl_Obj *fileName = Xtl_NewStringObj(path, -1);
            Xtl_SetVar(ip, "source_fixture", fileName, XTL_GLOBAL_ONLY);
            Xtl_DecrRefCount(fileName);
            CHECK("proc srcp {} { source $::source_fixture; return $sourced_var }; srcp","41");
            CHECK("source $source_fixture; sourced_double 21","42");
            CHECK("list [expr {$sourced_script eq $source_fixture}] [info script]","1 {}");
            CHECK("info exists sourced_var","1");
            CHECK("info exists no_such_var_xyz","0");
        } else {
            if (fd >= 0) close(fd);
            fprintf(stderr, "FAIL: cannot write source fixture\n");
            fails++;
        }
        if (fd >= 0) remove(path);
        free(path);
    }
    // dict core
    CHECK("set d [dict create a 1 b 2]; dict get $d b","2");
    CHECK("set d [dict create a 1]; dict set d c 3; dict get $d c","3");
    CHECK("set d [dict create a 1 b 2]; dict size $d","2");
    CHECK("set d [dict create a 1 b 2]; dict keys $d","a b");
    CHECK("dict exists {a 1} a","1");
    CHECK("dict exists {a 1} z","0");
    CHECK("set d [dict create a 1 b 2]; dict unset d a; set d","b 2");
    CHECK("set d [dict create]; dict append d n x; dict append d n y; dict get $d n","xy");
    CHECK("set d [dict create]; dict set d k1 k2 deep; dict get $d k1 k2","deep");
    /* Procedure frames, default formals, completion options and cleanup. */
    CHECK("proc defaults {{a 2} args} {list $a $args}; list [defaults] [defaults x y z]",
          "{2 {}} {x {y z}}");
    CHECK("set scopeSecret 4; proc ownScope {} {catch {set scopeSecret}}; ownScope", "1");
    CHECK("proc redefined {} {proc redefined {} {return new}; return old}; list [redefined] [redefined]",
          "old new");
    CHECK("proc innerReturn {} {return -level 2 skip}; proc outerReturn {} {innerReturn; return bad}; outerReturn",
          "skip");
    CHECK("set code [catch {return -code error -errorcode {DEMO SAMPLE} failed} msg opts];"
          "list $code $msg [dict get $opts -code] [dict get $opts -errorcode] [dict get $opts -level]",
          "2 failed 1 {DEMO SAMPLE} 1");
    CHECK("try {throw {DEMO SAMPLE} failed} trap DEMO {msg opts} {list $msg [dict get $opts -errorcode]}"
          " finally {set cleaned 1}; list $cleaned $msg", "1 failed");
    CHECK("lmap {a b} {1 2 3} c {x y z} {list $a $b $c}", "{1 2 x} {3 {} y} {{} {} z}");
    CHECK("if 1 {set a no} elseif 1 {set a wrong}; switch -glob $a {n* - other {set a yes} default {set a bad}}; set a",
          "yes");
    CHECK("switch -regexp -matchvar matches -indexvar ranges ax12z {"
          "{x([0-9]+)} {list $matches $ranges} default {set a bad}}",
          "{x12 12} {{1 3} {2 3}}");
    CHECK("switch -integer 0x10 16 {set a same} default {set a bad}", "same");
    /* Arrays remain arrays when emptied; aliases survive an unset. */
    CHECK("array set table {key first other second}; unset table(key); unset table(other);"
          "list [array exists table] [array size table] [catch {set table scalar}]", "1 0 1");
    CHECK("set {table( )} spaced; list [set {table( )}] [array names table -exact { }]", "spaced {{ }}");
    CHECK("array default set points 7; array set points {first 1};"
          "list $points(first) $points(other) [array size points] [array default get points]",
          "1 7 1 7");
    CHECK("proc viaAlias {} {upvar 1 target alias; unset alias; set alias new};"
          "proc caller {} {set target old; viaAlias; set target}; caller", "new");
    CHECK("proc intoCaller {} {uplevel 1 {set callerValue 44}};"
          "proc callerScope {} {intoCaller; return $callerValue}; callerScope", "44");
    CHECK("set seen {}; proc notify {tag name index op} {set ::seen [list $tag $name $index $op]};"
          "trace add variable table(key) {read write} {notify marker}; set table(key) value; set table(key); set seen",
          "marker table key read");
    CHECK("trace info variable table(key)", "{{read write} {notify marker}}");
    CHECK("proc refuse {args} {error blocked}; trace add variable guarded write refuse;"
          "catch {set guarded value} msg; set msg", "can't set \"guarded\": blocked");
    CHECK("proc rewrite {name key op} {set ::watched 777};"
          "trace add variable watched write rewrite; set watched 1", "777");
    CHECK("proc clearTrace {name key op} {upvar 1 $name target; trace remove variable target write rewrite};"
          "trace add variable watched write clearTrace; set watched 2", "2");
    CHECK("proc finallyReturn {} {try {return done} finally {set ::cleaned 3}};"
          "list [finallyReturn] $cleaned", "done 3");
    CHECK("namespace eval demo {variable slot 41; proc readSlot {} {variable slot; incr slot}};"
          "list [namespace which demo::readSlot] [demo::readSlot] [namespace parent ::demo]", "::demo::readSlot 42 ::");
    CHECK("set callback [namespace eval demo {namespace code {list [namespace current]}}];"
          "{*}$callback {arg; with punctuation}", "::demo {arg; with punctuation}");
    CHECK("namespace eval demo {namespace eval child {namespace current}}", "::demo::child");
    CHECK("namespace delete ::demo; namespace exists ::demo", "0");
    if(fails) printf("%d tests failed\n",fails);
    else printf("all tests passed\n");
    Xtl_DeleteInterp(ip);
    return fails?1:0;
}
