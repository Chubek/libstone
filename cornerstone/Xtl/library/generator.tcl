# Explicit continuation protocol: step receives state + arguments and returns
# {state NEW_STATE done BOOLEAN value VALUE}. This is not Tcl's stackful yield.
namespace eval ::xtl::generator { variable serial 0 }
proc ::xtl::generator::create {step initial} {
    variable serial
    set name ::xtl::generator::g[incr serial]
    namespace eval $name [list set step $step]
    namespace eval $name [list set state $initial]
    namespace eval $name {set done 0; set busy 0}
    proc $name {method args} [format {%s $method {*}$args} [list ::xtl::generator::dispatch $name]]
    return $name
}
proc ::xtl::generator::dispatch {name method args} {
    if {[namespace eval $name {set busy}]} {error "generator already running"}
    switch -- $method {
        done {if {[llength $args]} {error "wrong # args"}; return [namespace eval $name {set done}]}
        destroy {if {[llength $args]} {error "wrong # args"}; rename $name {}; namespace delete $name; return}
        next {
            if {[namespace eval $name {set done}]} {error "generator exhausted"}
            set step [namespace eval $name {set step}]
            set state [namespace eval $name {set state}]
            namespace eval $name {set busy 1}
            set code [catch {
                set reply [{*}$step $state {*}$args]
                set newstate [dict get $reply state]
                set done [expr {!![dict get $reply done]}]
                set value [dict get $reply value]
            } message options]
            namespace eval $name {set busy 0}
            if {$code} {return -options $options $message}
            namespace eval $name [list set state $newstate]
            namespace eval $name [list set done $done]
            return $value
        }
        default {error "unknown generator method: $method"}
    }
}
package provide xtl::generator 0.1
