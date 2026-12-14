proc check {condition} {
    if {![uplevel 1 [list expr $condition]]} {error "failed: $condition"}
}
check {[concat {  a b  } {} { c }] eq {a b c}}
check {[concat] eq {}}
check {[concat {{a b}} c] eq {{a b} c}}
set n 0
set timing [time {incr n} 3]
check {$n == 3}
check {[lrange $timing 1 end] eq {microseconds per iteration}}
check {[lindex $timing 0] >= 0}
check {[time {error should-not-run} 0] eq {0 microseconds per iteration}}
check {[catch {time {error marker} 2} msg] == 1 && $msg eq "marker"}
check {[catch {time {} bad}] == 1}
