proc fscheck {expected script} {
    set actual [uplevel 1 $script]
    if {![string equal $expected $actual]} {
        error "expected <$expected>, got <$actual> from <$script>"
    }
}

fscheck {/ a b} {file split /a//b/}
fscheck {} {file split {}}
fscheck a/b/c {file join a//b {c}}
fscheck {/a b/c d} {file join / {a b} {c d}}
fscheck /absolute/name {file join ignored /absolute name}
fscheck a/b {file nativename a//b/}
fscheck a {file dirname a//b/}
fscheck . {file dirname {}}
fscheck / {file dirname /}
fscheck b {file tail a//b/}
fscheck {} {file tail /}
fscheck .gz {file extension a/file.tar.gz}
fscheck a/file.tar {file rootname a/file.tar.gz}
fscheck {} {file extension a.x/}
fscheck relative {file pathtype ~someone/test}
fscheck absolute {file pathtype /tmp}
fscheck / {file separator}
fscheck / {lindex [file volumes] end}
fscheck native {file system /tmp}
fscheck 1 {file isdirectory /tmp/opencode}
fscheck 0 {file isfile /tmp/opencode}
fscheck 1 {file exists /tmp/opencode}
fscheck 0 {file exists /tmp/opencode/xtl-fs-no-such-entry-31f2d}
fscheck directory {file type /tmp/opencode}
fscheck directory {dict get [file stat /tmp/opencode] type}
fscheck directory {file stat /tmp/opencode info; set info(type)}
fscheck [file home] {file tildeexpand ~/}
fscheck literal~name {file tildeexpand literal~name}
fscheck 1 {catch {file size /tmp/opencode/xtl-fs-no-such-entry-31f2d}}
fscheck 1 {catch {file readlink /tmp/opencode}}
fscheck 1 {catch {file unknown /tmp}}
fscheck 1 {catch {file s /tmp}}
fscheck [pwd] {
    set old [pwd]
    cd /tmp/opencode
    cd $old
    pwd
}
fscheck 1 {catch {cd /tmp/opencode/xtl-fs-no-such-entry-31f2d}}

set work [file tempdir /tmp/opencode/xtl-filesystem]
set old [pwd]
try {
    cd $work
    file mkdir src/tree/sub dst
    set fd [open src/tree/sub/data wb]
    puts -nonewline $fd [binary format H* 006162ff0d0a]
    close $fd
    file attributes src/tree/sub/data -permissions 0o640
    file link -symbolic src/link tree/sub

    fscheck {} {file normalize {}}
    fscheck [file join [pwd] src link] {file normalize src/link/.}
    fscheck [file join [pwd] src tree missing] {file normalize src/link/.././missing}
    fscheck [file join [pwd] src tree sub missing other] {
        file normalize src/link/missing/path/../other
    }
    file mkdir src/missing/target
    file link -symbolic src/dangling missing/target
    file delete -force src/missing
    fscheck [file join [pwd] src dangling] {file normalize src/dangling}
    fscheck [file join [pwd] src dangling x] {file normalize src/dangling/x}
    fscheck [file join [pwd] src missing x] {file normalize src/dangling/../x}
    fscheck [file join [pwd] src dangling y] {file normalize src/dangling/x/../y}

    file copy src/tree src/link dst
    fscheck link {file type dst/link}
    fscheck tree/sub {file readlink dst/link}
    set fd [open dst/tree/sub/data rb]
    fscheck 006162ff0d0a {binary encode hex [read $fd]}
    close $fd
    fscheck 0o640 {file attributes dst/tree/sub/data -p}

    file attributes dst/tree/sub/data -permissions u+x,g=r,o=
    fscheck 0o740 {file attributes dst/tree/sub/data -permissions}
    file attributes dst/tree/sub/data -permissions rw-r-----
    fscheck 0o640 {dict get [file attributes dst/tree/sub/data] -permissions}
    fscheck [file attributes src/tree/sub/data -owner] {file attributes dst/tree/sub/data -owner}
    fscheck 1 {catch {file attributes dst/tree/sub/data -permissions u+X}}
    fscheck 1 {catch {file copy src/tree dst}}
    fscheck 1 {catch {file copy -force src/tree dst}}
    file mkdir dst/data
    fscheck 1 {catch {file copy -force src/tree/sub/data dst}}
    file delete dst/data
    fscheck 1 {catch {file delete dst/tree}}
    fscheck 1 {file exists dst/tree/sub/data}

    file rename dst/link dst/moved
    fscheck link {file type dst/moved}
    fscheck 0 {file exists dst/link}
    file copy dst/tree/sub/data dst/existing
    fscheck 1 {catch {file rename dst/tree/sub/data dst/existing}}
    file rename -force dst/tree/sub/data dst/existing
    fscheck 0 {file exists dst/tree/sub/data}
    fscheck 6 {file size dst/existing}
    fscheck 1 {catch {file delete dst/existing dst/tree src}}
    fscheck 0 {file exists dst/existing}
    fscheck 1 {file exists src}

    close [open -leading w]
    file copy -- -leading dst
    file rename -- -leading -renamed
    file delete -- -renamed
    file link -symbolic dst/external [file normalize src]
    file delete -force dst missing
    fscheck 0 {file exists dst}
    fscheck 1 {file exists src/link/data}

    file mkdir readonly
    close [open readonly/child w]
    file attributes readonly -permissions 0o500
    file delete -force readonly
    fscheck 0 {file exists readonly}
} finally {
    cd $old
    file delete -force -- $work
}
