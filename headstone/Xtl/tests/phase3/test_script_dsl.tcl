package require xtl::dsl 0.1
proc check {condition} {
    if {![uplevel 1 [list expr $condition]]} {error "failed: $condition"}
}
set grammar {program = number ('+' number)*; number = [0-9]+;}
set caps [xtl::dsl parse $grammar 12+30]
check {[lindex $caps 0] eq {program 0 5 3}}
check {[lindex $caps 1] eq {number 0 2 2}}
check {[catch {xtl::dsl parse $grammar 12+}]}
proc analyze {tag input source captures} {
    if {$tag ne "check tag" || $input ne $source || [llength $captures] != 3} {
        error "bad stage arguments"
    }
    return $input
}
proc emit {input source captures} {return [list expr $input]}
xtl::dsl define ::arithmetic $grammar [list [list analyze {check tag}] emit]
check {[arithmetic compile 12+30] eq {expr 12+30}}
check {[arithmetic eval 12+30] == 42}
check {[catch {arithmetic eval 12+}]}
check {[catch {xtl::dsl define ::arithmetic $grammar {emit}}]}
check {[catch {xtl::dsl define ::broken {start = nonexistent;} {emit}}]}
check {[llength [info commands ::broken]] == 0}
proc selfdelete {input source captures} {
    rename ::selfdsl {}
    return [list expr $input]
}
xtl::dsl define ::selfdsl $grammar {selfdelete}
check {[selfdsl eval 20+22] == 42}
check {[llength [info commands ::selfdsl]] == 0}
