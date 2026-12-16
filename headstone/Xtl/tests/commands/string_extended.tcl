proc check {expected script} {
    set actual [uplevel 1 $script]
    if {![string equal $expected $actual]} {
        error "expected <$expected>, got <$actual> from <$script>"
    }
}

# Indices are Unicode code points, not UTF-8 bytes.
check {4 é 😀a 2 1 -1} {
    list [string length aé😀a] [string index aé😀a 1] \
        [string range aé😀a 2 end] [string first 😀 aé😀a] \
        [string last é😀 aé😀a end] [string last é😀 aé😀a 1]
}
check {abXXc aXXbc Xabc abcX a😀X😀c a😀c} {
    list [string insert abc end-1 XX] [string insert abc end-2 XX] \
        [string insert abc end-9 X] [string insert abc end X] \
        [string replace aé😀c 1 1 😀X] [string replace aé😀c 1 1]
}
check {1 XX Xbc ab 0 1} {
    list [string match -n {é?} Éx] [string map -n {é X} éÉ] \
        [string map {aa X a Y} aabc] [string map {abc X} ab] \
        [string equal -length 2 aX ay] [string equal -nocase É é]
}
check {1 1 1 1 1} {
    list [catch {string match - a a}] [catch {string map - {a b} a}] \
        [catch {string compare - a b}] [catch {string is alpha - a}] \
        [catch {string compare -length a b}]
}
check {1 1 1 1} {
    set fail untouched
    set valid [string is digit -failindex fail ١٢]
    set unchanged [string equal $fail untouched]
    set bad [string is digit -failindex fail ١x]
    list $valid $unchanged [string equal $bad 0] $fail
}
check {1 {bad option "-bad": must be -nocase} 1 {bad option "-": must be -nocase}} {
    set a [catch {string map -bad {a b} a} am]
    set b [catch {string match - a a} bm]
    list $a $am $b $bm
}
