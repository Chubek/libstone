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
