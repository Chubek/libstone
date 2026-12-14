# lists.tcl -- pure-Tcl list helpers for Xtl (see docs/compatibility.md).
#
# Loaded explicitly with `source`; the core list commands (list, llength,
# lindex, lappend) live in C. Reference semantics match Tcl 8.6.

# Repeat value count times (count <= 0 yields the empty list).
proc lrepeat {count value} {
    set out {}
    for {set i 0} {$i < $count} {incr i} {
        lappend out $value
    }
    return $out
}

# Reverse a list.
proc lreverse {lst} {
    set out {}
    set n [llength $lst]
    for {set i [expr {$n - 1}]} {$i >= 0} {incr i -1} {
        lappend out [lindex $lst $i]
    }
    return $out
}

# Range slice: elements first..last (inclusive, 0-based, like Tcl lrange).
proc lrange_step {lst first last} {
    set out {}
    set n [llength $lst]
    if {$first < 0} { set first 0 }
    if {$last >= $n} { set last [expr {$n - 1}] }
    for {set i $first} {$i <= $last} {incr i} {
        lappend out [lindex $lst $i]
    }
    return $out
}
