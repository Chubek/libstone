proc check {expected script} {
    set actual [uplevel 1 $script]
    if {![string equal $expected $actual]} {
        error "expected <$expected>, got <$actual> from <$script>"
    }
}

check "fallback 0 1 1" {
    list [dict getdef {a {b 1}} a missing fallback] \
        [dict exists {a broken} a b] \
        [catch {dict getdef {a broken} a b fallback}] \
        [catch {dict get {a broken} a b}]
}
check "{a 1 c 3} {b 2} {a 10 c 30}" {
    list [dict filter {a 1 b 2 c 3} key a c] \
        [dict filter {a 1 b 2 c 3} value 2] \
        [dict map {k v} {a 1 b 2 c 3} {
            if {$k eq "b"} {continue}
            expr {$v * 10}
        }]
}
check "1 body {outer {a 9 b 2}} 2" {
    set d {outer {a 1 b 2}}
    set code [catch {dict with d outer {set a 9; error body}} msg]
    list $code $msg $d $b
}
check "0 done {other 3}" {
    set d {outer {a 1}}
    set code [catch {dict with d outer {set a 8; set d {other 3}; set result done}} msg]
    list $code $msg $d
}
check "0 done 0" {
    set d {a 1}
    set code [catch {dict update d a x {set x 7; unset d; set result done}} msg]
    list $code $msg [info exists d]
}
check "1 {a {b 1}} 1" {
    set d {a {b 1}}
    set code [catch {dict unset d missing child}]
    list $code $d [catch {dict set d a b c 3}]
}
check "{a 1 b 5 c 7} 1" {
    set d {a 1 b 2}
    dict update d b x c y {set x 5; set y 7}
    list $d [catch {dict incr d a nope}]
}
check "{TCL LOOKUP DICT absent} {TCL LOOKUP DICT missing} {a {b 1}}" {
    catch {dict get {} absent} msg options
    set getcode [dict get $options -errorcode]
    set d {a {b 1}}
    catch {dict unset d missing child} msg options
    list $getcode [dict get $options -errorcode] $d
}
check "{TCL LOOKUP SUBCOMMAND s} {TCL LOOKUP INDEX filterType bad}" {
    catch {dict s} msg options
    set subcode [dict get $options -errorcode]
    catch {dict filter {} bad} msg options
    list $subcode [dict get $options -errorcode]
}
check "1 {missing value to go with key}" {
    set d {a 1}
    set code [catch {dict update d a x {set d bad; error body}} msg]
    list $code $msg
}
