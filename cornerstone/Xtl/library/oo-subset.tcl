# An opt-in, script-level class model. Not a replacement for full TclOO.
namespace eval ::xtl::oo { variable serial 0 }
namespace eval ::xtl::oo::classes {}
namespace eval ::xtl::oo::objects {}
proc ::xtl::oo::qualify {name caller} {
    if {[string match ::* $name]} {return $name}
    if {$caller eq "::"} {return ::$name}
    return ${caller}::$name
}
proc ::xtl::oo::class {operation name definition} {
    if {$operation ne "create"} {error "expected class create name definition"}
    set name [qualify $name [uplevel 1 {namespace current}]]
    if {[namespace which -command $name] ne ""} {error "command already exists: $name"}
    variable serial
    set state ::xtl::oo::classes::c[incr serial]
    namespace eval $state {variable methods {}; variable fields {}; variable constructor {}; variable destructor {}; variable instances 0}
    proc ${state}::variable {args} {
        # Fully qualify variable here: this class DSL itself has a variable command.
        ::variable fields
        foreach name $args {
            if {![regexp {^[A-Za-z_][A-Za-z_0-9]*$} $name] || [string match __xtl_* $name]} {error "invalid object field: $name"}
            if {$name ni $fields} {lappend fields $name}
        }
    }
    proc ${state}::constructor {arglist body} {::variable constructor; set constructor [list $arglist $body]}
    proc ${state}::destructor {body} {::variable destructor; set destructor [list {} $body]}
    # method must use the builtin, not the class DSL's shadowing variable.
    proc ${state}::method {name arglist body} {::variable methods; dict set methods $name [list $arglist $body]}
    if {[catch {namespace eval $state $definition} message options]} {
        namespace delete $state
        return -options $options $message
    }
    proc $name {method args} [format {%s $method {*}$args} [list ::xtl::oo::classdispatch $state $name]]
    return $name
}
proc ::xtl::oo::runmethod {state spec args} {
    set class [namespace eval $state {set __xtl_class}]
    set fields [namespace eval $class {set fields}]
    set body ""
    foreach field $fields {append body [list ::variable $field] "\n"}
    append body [lindex $spec 1]
    return [apply [list [lindex $spec 0] $body $state] {*}$args]
}
proc ::xtl::oo::classdispatch {state public method args} {
    variable serial
    if {$method eq "destroy"} {
        if {[llength $args]} {error "wrong # args: destroy"}
        if {[namespace eval $state {set instances}] != 0} {error "class still has instances"}
        rename $public {}; namespace delete $state; return
    }
    if {$method eq "new"} {
        set name ::xtl::oo::objects::instance[incr serial]
    } elseif {$method eq "create" && [llength $args]} {
        set name [qualify [lindex $args 0] [uplevel 2 {namespace current}]]
        set args [lrange $args 1 end]
    } else {error "expected new, create, or destroy"}
    if {[namespace which -command $name] ne ""} {error "command already exists: $name"}
    set obj ::xtl::oo::objects::o[incr serial]
    namespace eval $obj [list set __xtl_class $state]
    namespace eval $obj [list set __xtl_name $name]
    namespace eval $obj {set __xtl_destroying 0}
    proc ${obj}::my {method args} [format {%s $method {*}$args} [list ::xtl::oo::invoke $obj]]
    proc ${obj}::self {} [list return $name]
    proc $name {method args} [format {%s $method {*}$args} [list ::xtl::oo::invoke $obj]]
    namespace eval $state {incr instances}
    set ctor [namespace eval $state {set constructor}]
    if {[catch {
        if {$ctor eq ""} {
            if {[llength $args]} {error "constructor takes no arguments"}
        } else {runmethod $obj $ctor {*}$args}
    } message options]} {
        rename $name {}; namespace delete $obj; namespace eval $state {incr instances -1}
        return -options $options $message
    }
    return $name
}
proc ::xtl::oo::invoke {state method args} {
    set class [namespace eval $state {set __xtl_class}]
    set public [namespace eval $state {set __xtl_name}]
    if {$method eq "destroy"} {
        if {[llength $args]} {error "wrong # args: destroy"}
        if {[namespace eval $state {set __xtl_destroying}]} {error "recursive destruction"}
        namespace eval $state {set __xtl_destroying 1}
        set dtor [namespace eval $class {set destructor}]
        set code [catch {if {$dtor ne ""} {runmethod $state $dtor}} message options]
        rename $public {}; namespace delete $state; namespace eval $class {incr instances -1}
        if {$code} {return -options $options $message}
        return
    }
    set methods [namespace eval $class {set methods}]
    if {![dict exists $methods $method]} {error "unknown method: $method"}
    return [runmethod $state [dict get $methods $method] {*}$args]
}
package provide xtl::oo 0.1
