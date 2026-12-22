# Local, indexed Tcl packages. Sources and pkgIndex.tcl are trusted code.
namespace eval ::xtl::localpkg {}
proc ::xtl::localpkg::component {value} {
    if {![regexp {^[A-Za-z0-9][A-Za-z0-9_.:-]*$} $value] || $value in {. ..}} {
        error "invalid package store path component: $value"
    }
    return $value
}
proc ::xtl::localpkg::path {root name version} {
    if {![regexp {^[0-9]+([.][0-9]+)*([ab][0-9]+)?$} $version]} {error "invalid package version: $version"}
    return [file join [file normalize $root] [component $name]-$version]
}
proc ::xtl::localpkg::use {root} {
    set root [file normalize $root]
    if {$root ni $::auto_path} {lappend ::auto_path $root}
    return $root
}
proc ::xtl::localpkg::install {root name version sourceDir} {
    set target [path $root $name $version]
    set root [file dirname $target]
    set sourceDir [file normalize $sourceDir]
    if {![file isdirectory $sourceDir] || ![file isfile [file join $sourceDir pkgIndex.tcl]]} {
        error "package source must contain pkgIndex.tcl"
    }
    if {[file exists $target]} {error "package version already installed: $target"}
    file mkdir $root
    set staging [file tempdir [file join $root .xtl-stage]]
    try {
        file copy $sourceDir [file join $staging package]
        file rename [file join $staging package] $target
    } finally {file delete -force -- $staging}
    use $root
    return $target
}
proc ::xtl::localpkg::require {root name version} {
    use $root
    return [package require -exact $name $version]
}
proc ::xtl::localpkg::remove {root name version} {
    set target [path $root $name $version]
    if {![file exists $target]} {error "package version not installed"}
    # Forgetting a package doesn't undo executed commands; don't pretend to unload it.
    if {[package provide $name] ne ""} {error "package loaded; remove from a fresh interpreter"}
    file delete -force -- $target
}
package provide xtl::localpkg 0.1
