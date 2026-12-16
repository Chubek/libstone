proc check {expected script} {
    set actual [uplevel 1 $script]
    if {![string equal $expected $actual]} {
        error "expected <$expected>, got <$actual> from <$script>"
    }
}

check "1 abc b {}" {
    regexp {a(b)c(d)?} abc whole one two
    list 1 $whole $one $two
}
check "{1 2} {2 2} {-1 -1}" {
    regexp -indices {é(.)?(z)?} aé😀 m a b
    list $m $a $b
}
check "ab b ac c" {regexp -all -inline {a(.)} {ab ac}}
check "2 b" {
    set n [regexp -all {(.)} ab match group]
    list $n $group
}
check "1 0 1" {
    list [regexp {\mfoo\M} {a foo!}] [regexp {\mfoo\M} foobar] \
         [regexp -nocase {é} É]
}
check "{2 2} {3 3}" {regexp -start 2 -all -inline -indices {.} aé😀z}
check "0 1 1" {
    list [regexp -linestop {a.b} "a\nb"] \
         [regexp {a.b} "a\nb"] [regexp -lineanchor {^b} "a\nb"]
}
check "0 1 1" {
    list [regexp {(?n)a.b} "a\nb"] [regexp {(?s)a.b} "a\nb"] \
         [regexp -start 2 {\A.} abcd]
}
check "XXbXcX" {regsub -all {a*} abc X}
check "a<b:b>c b xyz" {regsub {(b)} {abc b xyz} {<&:\1>}}
check "2 XbX XbX" {
    set n [regsub -all a aba X result]
    list $n $result [regsub -all a aba X]
}
check "a<b>c<d>" {
    proc wrap {whole group} {return "<$group>"}
    regsub -all -command {(b|d)} abcd {wrap}
}
check "1 1" {list [catch {regexp -inline a a v}] [catch {regexp {(} x}]}
check 1 {regexp -expanded -- {***=a #.[]} {before a #.[] after}}
check 1 {regexp -- {***:(?iq)a+b} {A+B}}
check {a+b a+b} {regexp -all -inline {(?q)a+b} {a+b ab a+b}}
check abXcd {regsub {***=+} {ab+cd} X}
check 1 {regexp {\u3a9\U1f600\x21} {Ω😀!}}
check 1 {regexp {\B[\b]\v\c?} "\\\b\v\u001f"}
check 0 {regexp {\v} "\r"}
check 1 {catch {regexp {\Qfoo\E} foo}}
check 0 {regexp -line {[^]a]} "\n"}
check 1 {regexp -line {[^-a]} .}
check 0 {regexp -line {\D} "\n"}
check 1 {regexp {(?x)a # \R ignored} a}
check 1 {regexp {a(?#\R)b} ab}
check b {regexp -line -start 2 -inline {^b} "a\nb"}
check {} {regexp -start end -inline {.} abc}
check {{8 7}} {regexp -start 8 -inline -indices {$} abc}
check abc {regsub -start 8 {$} abc X}
check XaXbXc {regsub -all {} abc X}
check XaXbXcX {regsub -all {()} abc X}
check {{1 2}} {regexp -inline -indices {a|aa} baa}
check {{0 1} {0 1} {2 1}} {regexp -inline -indices {(a|aa)(a*)} aa}
check {{0 3} {0 0} {1 3}} {regexp -inline -indices {(a+?)(a+)|x} aaaa}
check a {regexp -inline {a+?a*} aaaa}
check aaaa {regexp -inline {a+a*?} aaaa}
check aa {regexp -inline {a{1,1}?a+} aaaa}
check aaaa {regexp -inline {a{1}?a+} aaaa}
check ab {regexp -inline {a|ab(?=c)} abc}
check {aaaa aa} {regexp -inline {(a|aa)\1} aaaa}
check {b<aa:aa>c<aa:aa>} {regsub -all {(a|aa)} baacaa {<&:\1>}}
check 3 {llength [regexp -inline {(a*)(a*)} [string repeat a 10000]]}
