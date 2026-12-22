source [lindex $argv 0]
source [lindex $argv 1]
proc check {condition} {if {![uplevel 1 [list expr $condition]]} {error "failed: $condition"}}
set destroyed 0
::xtl::oo::class create Counter {
    variable n
    constructor {start} {set n $start}
    method incr {delta} {::incr n $delta}
    method get {} {return $n}
    method twice {} {return [my incr 2]}
    destructor {::incr ::destroyed}
}
set a [Counter new 10]
set b [Counter create second 3]
check {[$a twice] == 12 && [$a get] == 12 && [$b get] == 3}
check {[$b incr 4] == 7}
check {[catch {Counter destroy}] == 1}
$a destroy
$b destroy
check {$destroyed == 2}
Counter destroy
check {[namespace which -command ::Counter] eq ""}
proc step {state} {return [dict create state [expr {$state+1}] done [expr {$state>=2}] value $state]}
set g [::xtl::generator::create step 0]
check {[$g next] == 0 && ![$g done]}
check {[$g next] == 1 && ![$g done]}
check {[$g next] == 2 && [$g done]}
check {[catch {$g next}] == 1}
$g destroy
::xtl::oo::class create Parent {
    variable n
    constructor {initial} {set n $initial}
    method get {} {return $n}
    method label {} {return parent}
}
::xtl::oo::class create Left {
    superclass Parent
    method label {} {return "left,[next]"}
}
::xtl::oo::class create Right {
    superclass Parent
    method label {} {return "right,[next]"}
}
::xtl::oo::class create Mixin {
    method label {} {return "mixin,[next]"}
}
::xtl::oo::class create Child {
    superclass Left Right
    mixin Mixin
    method label {} {return "child,[next]"}
    method spy {args} {return [next {*}$args]}
    filter spy
}
set child [Child new 42]
check {[$child get] == 42}
check {[$child label] eq "mixin,child,left,right,parent"}
check {[catch {Parent destroy}] == 1}
$child destroy
Child destroy
Mixin destroy
Left destroy
Right destroy
Parent destroy
