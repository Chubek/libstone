proc check {expected script} {
    set actual [uplevel 1 $script]
    if {![string equal $expected $actual]} {
        error "expected <$expected>, got <$actual> from <$script>"
    }
}

check 0102ff00 {binary encode hex [binary format c4 {1 2 -1 0}]}
check 34121234 {binary encode hex [binary format sS 4660 4660]}
check 0000803f3ff0000000000000 {binary encode hex [binary format rQ 1.0 1.0]}
check 6162000063 {binary encode hex [binary format a4a ab c]}
check 07a0 {binary encode hex [binary format b5B3 11100 101]}
check 0f02 {binary encode hex [binary format h3 f021]}
check 61625a646566 {binary encode hex [binary format a6@2a abcdef Z]}
check {3 -1 4660 305419896} {
    set bytes [binary decode hex ff341212345678]
    set count [binary scan $bytes csI c s i]
    list $count $c $s $i
}
check {1 {1 2} unchanged} {
    set b unchanged
    set n [binary scan [binary decode hex 0102] c2i a b]
    list $n $a $b
}
check {1 255} {binary scan [binary decode hex ff] cu n; list 1 $n}
check {48656c6c6f Hello SGVsbG8=} {
    list [binary encode hex Hello] [binary decode base64 SGVsbG8=] [binary encode base64 Hello]
}
check {} {binary encode hex [binary decode hex 1]}
check 1 {catch {binary format z 1}}
