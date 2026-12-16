proc check {expected script} {
    set actual [uplevel 1 $script]
    if {![string equal $expected $actual]} {
        error "expected <$expected>, got <$actual> from <$script>"
    }
}

check {{#08d03f} 1.25 {  abc}} {
    list [format "#%02x%02x%02x" 8 208 63] [format %.2f 1.25] [format %5s abc]
}
check {{second first} 1 1} {
    list [format {%2$s %1$s} first second] \
        [catch {format %d}] [catch {format %q 1}]
}
check {8 208 63} {scan #08D03F {#%2x%2x%2x}}
check {12 3.5 word} {scan {12 3.5 word} {%d %f %s}}
check {53 42} {scan {42 53} {%2$d %1$d}}
check {2 -3} {scan {0b10 -0b11} {%b %b}}
check {{}} {scan 12 {%*d%d}}
check {ab 2 233} {scan {abé} {%[a-z]%n%c}}
check {7 {} {}} {scan 7 {%d %d %d}}
check {{} -1} {list [scan {} %d] [scan {} %d x]}
check {1 10 unchanged} {
    set x unchanged
    set y unchanged
    list [scan {10 x} {%d %d} x y] $x $y
}
check {1 1 1 1} {
    list [catch {scan x %Q}] [catch {scan x %2c}] \
        [catch {scan x {%d %2$d}}] [catch {scan x %d a b}]
}
