proc check {expected script} {
    set actual [uplevel 1 $script]
    if {![string equal $expected $actual]} {
        error "expected <$expected>, got <$actual> from <$script>"
    }
}

namespace eval introspect {
    proc sample {first {second {two words}} args} {list $first $second $args}
}
check {first second args} {info args ::introspect::sample}
check {list $first $second $args} {info body ::introspect::sample}
check {first second args} {namespace eval introspect {info args sample}}
check {first second args} {info ar ::introspect::sample}
check {1 {two words}} {
    list [info default ::introspect::sample second value] $value
}
check {0 {}} {
    set value old
    list [info default ::introspect::sample first value] $value
}
check {0 {}} {
    set value old
    list [info default ::introspect::sample args value] $value
}
check {1 unchanged} {
    set value unchanged
    list [catch {info default ::introspect::sample missing value}] $value
}
check 1 {catch {info args set}}
check 1 {catch {info body missing}}
check 1 {catch {info default ::introspect::sample}}
check 1 {catch {info default ::introspect::sample second ::missing::value}}

proc outer {arg} {inner $arg}
proc inner {arg} {
    list [info level] [info level 1] [info level 0] [info level -1] \
        [catch {info level -2}]
}
check {2 {outer {two words}} {inner {two words}} {outer {two words}} 1} {
    outer {two words}
}
check 1 {catch {info level 0}}

# A write trace may delete the procedure whose default is being queried.
proc erase {name element op} {rename ::introspect::sample {}}
trace add variable value write erase
check {1 {two words}} {
    list [info default ::introspect::sample second value] $value
}
trace remove variable value write erase
