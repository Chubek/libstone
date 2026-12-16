proc check {expected script} {
    set actual [uplevel 1 $script]
    if {![string equal $expected $actual]} {
        error "expected <$expected>, got <$actual> from <$script>"
    }
}

check {1 3 5} {lfilter x {0 1 2 3 4 5} {expr {$x % 2}}}
check {a {}} {
    lfilter {x y} {a b c} z {1 0 1} {expr {$z}}
}
check {1 3} {
    lfilter x {1 2 3 4} {
        if {$x == 2} {continue}
        if {$x == 4} {break}
        set x changed
        expr {1}
    }
}
check {1 1 1} {
    list [catch {lfilter {} {1} {expr 1}}] \
         [catch {lfilter x {1} {set x invalid}}] \
         [catch {lfilter x {1} {error failure}}]
}
check {x x 1 x} {
    set a {}
    set result [lset a 0 0 x]
    list $result $a [catch {lset a 0 4 z}] $a
}
check {b {a x c} {a b z} {b c}} {
    list [lindex {{a b} {c d}} {0 1}] [lreplace {a b c} 1 1 x] \
         [linsert {a b} end z] [lrange {a b c} 1 end]
}
check {1 2 {2 1}} {
    list [lsearch -sorted {a b b c} b] \
         [lsearch -bisect -integer {1 4 4 9} 5] \
         [lsearch -subindices -index 1 {{a x} {b y} {c z}} z]
}
