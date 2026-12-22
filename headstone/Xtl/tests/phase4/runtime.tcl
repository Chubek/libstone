proc eq {got expected} {if {$got ne $expected} {error "expected <$expected>, got <$got>"}}
proc fails {body} {if {![catch {uplevel 1 $body}]} {error "expected failure: $body"}}
eq [info coroutine] {}
proc nested {x} {
    set y [yield $x]
    return [expr {$y+1}]
}
proc body {} {
    set local 10
    set val [nested $local]
    return [yield [list $val [info coroutine] $local]]
}
eq [coroutine sample body] 10
eq [sample 20] {21 ::sample 10}
eq [sample done] done
eq [info commands sample] {}
fails {yield x}
proc blocked {} {yield hi; error BAD}
eq [coroutine discarded blocked] hi
rename discarded {}
eq [info commands discarded] {}
eq [coroutine suspended blocked] hi
# Nested independent coroutine on a parent coroutine stack.
proc parent {} {
    set x [coroutine child nested 5]
    set y [yield $x]
    return [child $y]
}
eq [coroutine p parent] 5
eq [p 40] 41
eq [info commands child] {}
proc transfer {} {return [yieldto list A B]}
eq [coroutine transferC transfer] {A B}
eq [transferC x y] {x y}
proc transferSelf {} {set r [yieldto selfC again];return "done:$r"}
eq [coroutine selfC transferSelf] done:again
eq [info commands selfC] {}
proc transferRemove {} {yieldto rename remoteC {};error BAD}
eq [coroutine remoteC transferRemove] {}
eq [info commands remoteC] {}
# Native hot procedure calls preserve late-bound dispatch and errors.
xtl::jit enable 1
proc callee {x} {expr {$x+1}}
proc caller {x} {set local $x; return [callee $local]}
eq [caller 7] 8
proc callee {x} {expr {$x+8}}
eq [caller 7] 15
if {[dict get [xtl::jit stats] compiled] < 1} {error "JIT did not compile"}
proc hotyield {x} {set v [yield $x]; return [expr {$v*2}]}
eq [coroutine hot hotyield 11] 11
eq [hot 12] 24
xtl::jit disable
# Native TclOO subset supports method redefinition for existing instances.
source [lindex $argv 0]
oo::class create Counter {
    variable n
    constructor {x} {set n $x}
    method get {} {return $n}
}
set obj [Counter new 3]
eq [$obj get] 3
oo::define Counter method get {} {return [expr {$n+1}]}
eq [$obj get] 4
fails {oo::define Counter {method get {} {return BAD}; superclass Missing}}
eq [$obj get] 4
oo::define Counter {renamemethod get fetch}
eq [$obj fetch] 4
fails {$obj get}
$obj destroy
Counter destroy
puts "phase4 runtime passed"
