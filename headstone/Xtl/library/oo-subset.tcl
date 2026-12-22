# Script-level object model: C3 method resolution, mixins, filters and next.
# Xtl's native TclOO C API and binary extension ABI are separate concerns.
namespace eval ::xtl::oo { variable serial 0; variable registry {} }
namespace eval ::xtl::oo::classes {}
namespace eval ::xtl::oo::objects {}
proc ::xtl::oo::qualify {name caller} {
    if {[string match ::* $name]} {return $name}
    if {$caller eq "::"} {return ::$name}
    return ${caller}::$name
}
proc ::xtl::oo::resolve {names caller} {
    variable registry
    set result {}
    foreach name $names {
        set qualified [qualify $name $caller]
        if {![dict exists $registry $qualified] && ![string match ::* $name]} {
            set qualified ::$name
        }
        if {![dict exists $registry $qualified]} {error "unknown class: $name"}
        set state [dict get $registry $qualified]
        if {$state in $result} {error "duplicate base class: $name"}
        lappend result $state
    }
    return $result
}
# Standard C3 merge: discard empty sequences, choose a head not in any tail.
proc ::xtl::oo::merge {sequences} {
    set result {}
    while {1} {
        set pending {}
        foreach seq $sequences {if {[llength $seq]} {lappend pending $seq}}
        if {![llength $pending]} {return $result}
        set candidate {}
        foreach seq $pending {
            set head [lindex $seq 0]
            set blocked 0
            foreach other $pending {
                if {$head in [lrange $other 1 end]} {set blocked 1; break}
            }
            if {!$blocked} {set candidate $head; break}
        }
        if {$candidate eq ""} {error "inconsistent class precedence"}
        lappend result $candidate
        set sequences {}
        foreach seq $pending {
            if {[lindex $seq 0] eq $candidate} {set seq [lrange $seq 1 end]}
            lappend sequences $seq
        }
    }
}
proc ::xtl::oo::linearize {state parents mixins} {
    set sequences {}
    foreach parent $parents {lappend sequences [namespace eval $parent {set mro}]}
    lappend sequences $parents
    set normal [linsert [merge $sequences] 0 $state]
    set sequences {}
    foreach mixin $mixins {lappend sequences [namespace eval $mixin {set mro}]}
    lappend sequences $normal [concat $mixins [list $state]]
    return [merge $sequences]
}
proc ::xtl::oo::class {operation name definition} {
    if {$operation ne "create"} {error "expected class create name definition"}
    set caller [uplevel 1 {namespace current}]
    set name [qualify $name $caller]
    if {[namespace which -command $name] ne ""} {error "command already exists: $name"}
    variable serial
    variable registry
    set state ::xtl::oo::classes::c[incr serial]
    namespace eval $state {
        variable methods {}; variable fields {}; variable constructor {}; variable destructor {}
        variable parents {}; variable mixins {}; variable filters {}; variable mro {}
        variable instances 0; variable derived 0
    }
    proc ${state}::variable {args} {
        ::variable fields
        foreach name $args {
            if {![regexp {^[A-Za-z_][A-Za-z_0-9]*$} $name] || [string match __xtl_* $name]} {error "invalid object field: $name"}
            if {$name ni $fields} {lappend fields $name}
        }
    }
    proc ${state}::constructor {arglist body} {::variable constructor; set constructor [list $arglist $body]}
    proc ${state}::destructor {body} {::variable destructor; set destructor [list {} $body]}
    proc ${state}::method {name arglist body} {::variable methods; dict set methods $name [list $arglist $body]}
    proc ${state}::superclass {args} {::variable parents; set parents $args}
    proc ${state}::mixin {args} {::variable mixins; set mixins $args}
    proc ${state}::filter {args} {::variable filters; set filters $args}
    if {[catch {
        namespace eval $state $definition
        if {[namespace which -command $name] ne ""} {error "command already exists: $name"}
        set parents [resolve [namespace eval $state {set parents}] $caller]
        set mixins [resolve [namespace eval $state {set mixins}] $caller]
        foreach base $mixins {if {$base in $parents} {error "class also listed as superclass"}}
        set mro [linearize $state $parents $mixins]
        namespace eval $state [list set parents $parents]
        namespace eval $state [list set mixins $mixins]
        namespace eval $state [list set mro $mro]
        foreach c $mro {
            foreach filter [namespace eval $c {set filters}] {
                if {![llength [methodchain $state $filter]]} {error "unknown filter: $filter"}
            }
        }
        proc $name {method args} [format {%s $method {*}$args} [list ::xtl::oo::classdispatch $state $name]]
    } message options]} {
        namespace delete $state
        return -options $options $message
    }
    foreach base [concat $parents $mixins] {namespace eval $base {incr derived}}
    dict set registry $name $state
    return $name
}
proc ::xtl::oo::methodchain {class method} {
    set chain {}
    foreach c [namespace eval $class {set mro}] {
        set methods [namespace eval $c {set methods}]
        if {[dict exists $methods $method]} {lappend chain [dict get $methods $method]}
    }
    return $chain
}
proc ::xtl::oo::specialchain {class kind} {
    set chain {}
    foreach c [namespace eval $class {set mro}] {
        set spec [namespace eval $c [list set $kind]]
        if {$spec ne ""} {lappend chain $spec}
    }
    return $chain
}
proc ::xtl::oo::runmethod {state spec args} {
    set class [namespace eval $state {set __xtl_class}]
    set fields {}
    foreach c [namespace eval $class {set mro}] {
        foreach field [namespace eval $c {set fields}] {
            if {$field ni $fields} {lappend fields $field}
        }
    }
    set body ""
    foreach field $fields {append body [list ::variable $field] "\n"}
    append body [lindex $spec 1]
    return [apply [list [lindex $spec 0] $body $state] {*}$args]
}
proc ::xtl::oo::runchain {state chain args} {
    if {![llength $chain]} {error "no next method implementation"}
    set previous [namespace eval $state {set __xtl_next}]
    namespace eval $state [list set __xtl_next [lrange $chain 1 end]]
    try {
        return [runmethod $state [lindex $chain 0] {*}$args]
    } finally {
        if {[namespace exists $state]} {namespace eval $state [list set __xtl_next $previous]}
    }
}
proc ::xtl::oo::nextmethod {state args} {
    return [runchain $state [namespace eval $state {set __xtl_next}] {*}$args]
}
proc ::xtl::oo::classdispatch {state public method args} {
    variable serial
    variable registry
    if {$method eq "destroy"} {
        if {[llength $args]} {error "wrong # args: destroy"}
        if {[namespace eval $state {set instances}] != 0} {error "class still has instances"}
        if {[namespace eval $state {set derived}] != 0} {error "class still has derived classes or mixins"}
        foreach base [namespace eval $state {concat $parents $mixins}] {namespace eval $base {incr derived -1}}
        dict unset registry $public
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
    namespace eval $obj {set __xtl_destroying 0; set __xtl_constructing 1; set __xtl_next {}; set __xtl_filtering 0}
    proc ${obj}::my {method args} [format {%s $method {*}$args} [list ::xtl::oo::invoke $obj]]
    proc ${obj}::self {} [list return $name]
    proc ${obj}::next {args} [format {%s {*}$args} [list ::xtl::oo::nextmethod $obj]]
    proc $name {method args} [format {%s $method {*}$args} [list ::xtl::oo::invoke $obj]]
    namespace eval $state {incr instances}
    set ctor [specialchain $state constructor]
    if {[catch {
        if {![llength $ctor]} {
            if {[llength $args]} {error "constructor takes no arguments"}
        } else {runchain $obj $ctor {*}$args}
    } message options]} {
        rename $name {}; namespace delete $obj; namespace eval $state {incr instances -1}
        return -options $options $message
    }
    namespace eval $obj {set __xtl_constructing 0}
    return $name
}
proc ::xtl::oo::invoke {state method args} {
    set class [namespace eval $state {set __xtl_class}]
    set public [namespace eval $state {set __xtl_name}]
    if {$method eq "destroy"} {
        if {[llength $args]} {error "wrong # args: destroy"}
        if {[namespace eval $state {expr {$__xtl_destroying || $__xtl_constructing}}]} {error "destruction during construction or destruction"}
        namespace eval $state {set __xtl_destroying 1}
        set dtor [specialchain $class destructor]
        set code [catch {if {[llength $dtor]} {runchain $state $dtor}} message options]
        rename $public {}; namespace delete $state; namespace eval $class {incr instances -1}
        if {$code} {return -options $options $message}
        return
    }
    set chain [methodchain $class $method]
    if {![llength $chain]} {error "unknown method: $method"}
    if {[namespace eval $state {set __xtl_filtering}]} {return [runchain $state $chain {*}$args]}
    set filters {}
    set seen {}
    foreach c [namespace eval $class {set mro}] {
        foreach f [namespace eval $c {set filters}] {
            if {$f ni $seen && $f ne $method} {
                lappend seen $f
                lappend filters [lindex [methodchain $class $f] 0]
            }
        }
    }
    if {![llength $filters]} {return [runchain $state $chain {*}$args]}
    namespace eval $state {set __xtl_filtering 1}
    try {
        return [runchain $state [concat $filters $chain] {*}$args]
    } finally {
        if {[namespace exists $state]} {namespace eval $state {set __xtl_filtering 0}}
    }
}
# Canonical entry points for the native subset. Do not provide TclOO's package
# name: the full TclOO package and its binary C stubs live in xtlsh-tcl91.
namespace eval ::oo {}
if {[namespace which -command ::oo::class] eq ""} {
proc ::oo::class {operation args} {
    if {$operation ne "create" || [llength $args] ni {1 2}} {
        error "native oo::class supports create name ?definition?"
    }
    set definition {}
    if {[llength $args] == 2} {set definition [lindex $args 1]}
    return [uplevel 1 [list ::xtl::oo::class create [lindex $args 0] $definition]]
}
}
# Transactional changes to methods, fields and special methods. Changing
# inheritance after creation requires recomputing descendant linearizations;
# reject it instead of corrupting the existing class graph.
proc ::xtl::oo::define {name args} {
    if {![llength $args]} {error "oo::define requires a definition"}
    variable registry
    set caller [uplevel 1 {namespace current}]
    set state [lindex [resolve [list $name] $caller] 0]
    set scratch ::xtl::oo::classes::edit[incr ::xtl::oo::serial]
    namespace eval $scratch {
        variable methods {}; variable fields {}; variable constructor {}; variable destructor {}
        proc method {name arglist body} {::variable methods; dict set methods $name [list $arglist $body]}
        proc variable {args} {
            ::variable fields
            foreach name $args {
                if {![regexp {^[A-Za-z_][A-Za-z_0-9]*$} $name] || [string match __xtl_* $name]} {error "invalid object field: $name"}
                if {$name ni $fields} {lappend fields $name}
            }
        }
        proc constructor {arglist body} {::variable constructor;set constructor [list $arglist $body]}
        proc destructor {body} {::variable destructor;set destructor [list {} $body]}
        proc superclass {args} {error "native oo::define cannot mutate inheritance"}
        proc mixin {args} {error "native oo::define cannot mutate mixins"}
        proc filter {args} {error "native oo::define cannot mutate filters"}
        proc deletemethod {args} {
            ::variable methods
            foreach name $args {
                if {![dict exists $methods $name]} {error "unknown method: $name"}
                dict unset methods $name
            }
        }
        proc renamemethod {old new} {
            ::variable methods
            if {![dict exists $methods $old] || [dict exists $methods $new]} {error "invalid method rename"}
            dict set methods $new [dict get $methods $old]
            dict unset methods $old
        }
    }
    try {
        foreach field {methods fields constructor destructor} {
            namespace eval $scratch [list set $field [namespace eval $state [list set $field]]]
        }
        if {[llength $args] == 1} {namespace eval $scratch [lindex $args 0]} else {
            namespace eval $scratch [list {*}$args]
        }
        # A filter may not be deleted on a class that declares it.
        set activeFilters {}
        dict for {public klass} $registry {lappend activeFilters {*}[namespace eval $klass {set filters}]}
        foreach f $activeFilters {
            if {![dict exists [namespace eval $scratch {set methods}] $f] &&
                [dict exists [namespace eval $state {set methods}] $f]} {
                error "cannot remove an active filter: $f"
            }
        }
        foreach field {methods fields constructor destructor} {
            namespace eval $state [list set $field [namespace eval $scratch [list set $field]]]
        }
    } finally {namespace delete $scratch}
    return
}
if {[namespace which -command ::oo::define] eq ""} {
proc ::oo::define {name args} {
    return [uplevel 1 [list ::xtl::oo::define $name {*}$args]]
}
}
package provide xtl::oo 0.1
