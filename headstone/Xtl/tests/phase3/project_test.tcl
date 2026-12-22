package require xtl::project 0.1
package require xtl::localpkg 0.1
package require xtl::oo 0.1
package require xtl::generator 0.1
proc check {condition} {
    if {![uplevel 1 [list expr $condition]]} {error "failed: $condition"}
}
set work [file tempdir]
try {
    ::xtl::project::init $work
    set seen {}
    ::xtl::project::task a {} {
        lappend ::seen a
        close [open a.out w]
    } {} {a.out}
    ::xtl::project::task b {a} {
        lappend ::seen b
        close [open b.out w]
    } {a.out} {b.out}
    ::xtl::project::default b
    check {[::xtl::project::plan] eq {a b}}
    check {[::xtl::project::build] eq {a b}}
    check {[::xtl::project::build] eq {}}
    check {$seen eq {a b}}
    ::xtl::project::task x {y} {}
    ::xtl::project::task y {x} {}
    check {[catch {::xtl::project::plan x}]}
    set src [file join $work source]
    file mkdir $src
    set chan [open [file join $src pkgIndex.tcl] w]
    puts $chan {package ifneeded testlocal 1.0 [list source [file join $dir testlocal.tcl]]}
    close $chan
    set chan [open [file join $src testlocal.tcl] w]
    puts $chan {package provide testlocal 1.0}
    close $chan
    set store [file join $work store]
    ::xtl::localpkg::install $store testlocal 1.0 $src
    check {[::xtl::localpkg::require $store testlocal 1.0] eq "1.0"}
    check {[catch {::xtl::localpkg::remove $store testlocal 1.0}]}
} finally {file delete -force -- $work}
