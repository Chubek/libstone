proc check {expected script} {
    set actual [uplevel 1 $script]
    if {![string equal $expected $actual]} {
        error "expected <$expected>, got <$actual> from <$script>"
    }
}

check "two {} two 1" {
    list [lindex {{zero one} {two three}} {end 0}] [lindex {zero one} -1] \
         [lindex {zero one two} 0+2] [catch {lindex {zero one} bad}]
}
check "{y z} {a x {}} {}" {
    list [lassign {a x y z} first second] \
         [list $first $second [lassign {} third]] $third
}
check "c {a {b c} d} {a {b d} z} {a {b d} Z} {Y Z}" {
    set xs {a {b c d} z}
    set popped [lpop xs 1 1]
    list $popped [lreplace {a q d} 1 1 {b c}] $xs [lset xs end Z] \
         [lrange [ledit xs 0 1 X Y] 1 end]
}
check "{a c e} {q p q p} {9 6 3}" {
    list [lremove {a b c d e} 1 end-1 1] [lrepeat 2 q p] [lseq 9 to 1 by -3]
}
check "{{first 2} {third 2} {second 10}} {third 2 second 10} 2" {
    set rows {{first 2} {second 10} {third 2}}
    list [lsort -integer -index end $rows] \
         [lsort -integer -stride 2 -index 1 {second 10 third 2}] \
         [lsearch -bisect -integer {1 4 4 9} 5]
}
check "{{a b} {c d}} {2 1}" {
    list [lsearch -all -inline -regexp {{a b} {v w} {c d}} {^[ac] }] \
         [lsearch -subindices -index 1 {{a x} {b y} {c z}} z]
}
check "4 2 1" {
    proc compareNumbers {direction a b} {expr {($a - $b) * $direction}}
    lsort -command {compareNumbers -1} {2 1 4}
}

check "4 é 😀a AÉ😀 cab" {
    list [string length aé😀b] [string index aé😀b end-2] [string range aé😀a 2 end] \
         [string toupper aé😀] [string reverse bac]
}
check "1 0 1 3 2" {
    list [string match -nocase {é?*} É😀abc] [string equal -length 2 aX ay] \
         [string is digit -strict ١٢] [string first bc aabbc] [string last aa aaaa]
}
check "0 4 0 8 {}" {
    list [string is integer -failindex a 0o36963] $a \
         [string is double -failindex b {   1.0e4e4  }] $b [string repeat x -1]
}
check "{a {} b {}} a--b- Xbc Xc" {
    set parts [split a,,b, ,]
    list $parts [join $parts -] [string map {aa X a Y} aabc] [string replace abc 0 1 X]
}

check "2 {a b} {a 3 b 2} 7 fallback" {
    set d [dict create a 1 b 2 a 3]
    list [dict size $d] [dict keys $d] [dict get $d] \
         [dict get [dict merge $d {c 6 b 7}] b] [dict getdef $d absent child fallback]
}
check "{b 2} {A 2 B 3} 9223372036854775808 {x y z}" {
    set d {a 9223372036854775807 b 2}
    set high [dict incr d a]
    dict lappend d items x y z
    list [dict filter $d key b] \
         [dict map {key val} {a 1 b 2} {set key [string toupper $key]; incr val}] \
         [dict get $high a] [dict get $d items]
}
check "1 body {a 8 nested {p 7}} 2" {
    set d {a 1 nested {p 2}}
    set code [catch {dict update d a x {set x 8; error body}} message]
    set inner [dict with d nested {set original $p; set p 7; set original}]
    list $code $message $d $inner
}
check "1 {nested x orphan} 1 {a {b c}}" {
    set d {nested x orphan}
    set l {{a {b c}}}
    list [catch {dict append d missing}] $d \
         [catch {lset l 1 2 no}] [lindex $l 0]
}
check "{a 1 c 3} 2" {
    set seen {}
    set d {a 1 b 2 c 3 d 4}
    dict for {k v} $d {
        if {$k eq "b"} {continue}
        if {$k eq "d"} {break}
        lappend seen $k $v
    }
    list $seen [dict size [dict filter $d script {k v} {expr {$v % 2 == 0}}]]
}
