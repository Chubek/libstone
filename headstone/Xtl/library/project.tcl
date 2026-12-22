# Local project/task and package-store support for trusted Tcl manifests.
namespace eval ::xtl::project {
    variable tasks {}
    variable metadata {}
    variable root [pwd]
    variable default {}
}
proc ::xtl::project::init {directory} {
    variable tasks {}; variable metadata {}; variable default {}
    variable root
    set root [file normalize $directory]
}
proc ::xtl::project::metadata {args} {
    variable metadata
    if {[llength $args] % 2} {error "metadata requires key/value pairs"}
    foreach {key value} $args {dict set metadata $key $value}
    return $metadata
}
proc ::xtl::project::task {name dependencies recipe {inputs {}} {outputs {}}} {
    variable tasks
    if {$name eq "" || [dict exists $tasks $name]} {error "empty or duplicate task: $name"}
    # Validate that all three collections are well-formed Tcl lists now.
    llength $dependencies; llength $inputs; llength $outputs
    dict set tasks $name [dict create deps $dependencies recipe $recipe inputs $inputs outputs $outputs]
}
proc ::xtl::project::default {name} {
    variable default
    set default $name
}
proc ::xtl::project::visit {name marksVar orderVar} {
    variable tasks
    upvar 1 $marksVar marks $orderVar order
    if {![dict exists $tasks $name]} {error "unknown task: $name"}
    if {[dict exists $marks $name]} {
        if {[dict get $marks $name] eq "active"} {error "task dependency cycle at $name"}
        return
    }
    dict set marks $name active
    foreach dep [dict get $tasks $name deps] {visit $dep marks order}
    dict set marks $name done
    lappend order $name
}
proc ::xtl::project::plan {args} {
    variable default
    if {![llength $args]} {
        if {$default eq ""} {error "no task specified and no default"}
        set args [list $default]
    }
    set marks {}
    set order {}
    foreach name $args {visit $name marks order}
    return $order
}
proc ::xtl::project::outdated {spec} {
    set outputs [dict get $spec outputs]
    if {![llength $outputs]} {return 1}
    set oldest {}
    foreach path $outputs {
        if {![file exists $path]} {return 1}
        set stamp [file mtime $path]
        if {$oldest eq "" || $stamp < $oldest} {set oldest $stamp}
    }
    foreach path [dict get $spec inputs] {
        if {![file exists $path]} {error "missing task input: $path"}
        if {[file mtime $path] > $oldest} {return 1}
    }
    return 0
}
proc ::xtl::project::build {args} {
    variable tasks
    variable root
    set order [plan {*}$args]
    set old [pwd]
    set ran {}
    try {
        cd $root
        foreach name $order {
            set spec [dict get $tasks $name]
            set rebuild [outdated $spec]
            foreach dep [dict get $spec deps] {if {$dep in $ran} {set rebuild 1}}
            if {!$rebuild} continue
            uplevel #0 [dict get $spec recipe]
            foreach output [dict get $spec outputs] {
                if {![file exists $output]} {error "task $name did not produce $output"}
            }
            lappend ran $name
        }
    } finally {cd $old}
    return $ran
}
proc ::xtl::project::load {manifest} {
    set manifest [file normalize $manifest]
    init [file dirname $manifest]
    uplevel #0 [list source $manifest]
}
# Execute a trusted argv list through Xtl's POSIX command-channel interface.
# close checks the process exit status; no shell interpolation is performed.
proc ::xtl::project::run {args} {
    if {![llength $args]} {error "missing program"}
    set stream [open "|[list {*}$args]" r]
    try {set output [read $stream]} finally {close $stream}
    return $output
}
package provide xtl::project 0.1
