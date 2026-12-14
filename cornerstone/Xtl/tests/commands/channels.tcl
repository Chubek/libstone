# Run in an isolated working directory; the caller removes the test file.
proc check {expected script} {
    set actual [uplevel 1 $script]
    if {![string equal $expected $actual]} {
        error "expected <$expected>, got <$actual> from <$script>"
    }
}

# Pipeline words are Tcl list elements, including shell metacharacters.
set ch [open |[list /bin/printf {%s,%s,%s} {a b} {$HOME;*} {}]]
check 1 {llength [pid $ch]}
check {a b,$HOME;*,} {read $ch}
close $ch
set ch [open |[list /bin/printf %s abc | /usr/bin/tr a-z A-Z]]
check 2 {llength [pid $ch]}
check ABC {read $ch}
close $ch

# Closing the write side flushes queued bytes and gives cat EOF.
set ch [open {| /bin/cat} r+b]
puts -nonewline $ch [binary format H* 006162ff0d0a]
check 6 {chan pending output $ch}
chan close $ch w
check 0 {eof $ch}
check 1 {catch {close $ch write}}
check 1 {catch {puts $ch unexpected}}
check 006162ff0d0a {binary encode hex [read $ch]}
check 1 {eof $ch}
close $ch r

# A read-side close leaves a usable writer, including its buffered output.
set ch [open {| /bin/sh -c {cat >/dev/null}} r+]
puts $ch buffered
chan close $ch read
check 1 {catch {read $ch}}
puts $ch still-writable
close $ch write

set ch [open |[list /bin/cat << "one\ntwo"]]
check "one\ntwo" {read $ch}
close $ch
set ch [open |[list /bin/cat << "A\u0000B"] rb]
check 410042 {binary encode hex [read $ch]}
close $ch
set ch [open {| /bin/sh -c {printf error >&2} |& /bin/cat}]
check error {read $ch}
close $ch
set ch [open {| /bin/sh -c {printf error >&2} 2>@1}]
check error {read $ch}
close $ch

# Shell-free redirections to files and channel handles.
set pipeline_file xtl-channels-test.tmp
foreach op {> >>} {
    set ch [open |[list /bin/cat $op$pipeline_file] w]
    puts $ch hello
    close $ch
}
set ch [open |[list /bin/cat <$pipeline_file]]
check "hello\nhello\n" {read $ch}
close $ch
set dest [open $pipeline_file w+]
puts $dest prefix
set ch [open |[list /bin/sh -c {printf out; printf err >&2} >&@$dest] w]
close $ch
seek $dest 0
check "prefix\nouterr" {read $dest}
seek $dest 0
set ch [open |[list /bin/cat <@$dest]]
check "prefix\nouterr" {read $ch}
close $ch
close $dest
set ch [open |[list /bin/sh -c {printf err >&2} 2>$pipeline_file]]
check {} {read $ch}
close $ch
set ch [open $pipeline_file]
check err {read $ch}
close $ch

set ch [open {| /bin/sh -c {printf 'warning\n' >&2; exit 7}}]
set child [lindex [pid $ch] 0]
check 1 {catch {close $ch} message options}
check warning {set message}
check [list CHILDSTATUS $child 7] {dict get $options -errorcode}
set ch [open {| /bin/sh -c {printf 'warning\n' >&2}}]
check 1 {catch {close $ch} message options}
check warning {set message}
check NONE {dict get $options -errorcode}
set ch [open {| /bin/sh -c {kill -TERM $$}}]
set child [lindex [pid $ch] 0]
check 1 {catch {close $ch} message options}
check [list CHILDKILLED $child SIGTERM] {lrange [dict get $options -errorcode] 0 2}
check 1 {catch {open {| /bin/cat |}} message options}
check {TCL OPERATION EXEC PIPESYNTAX} {dict get $options -errorcode}
check 1 {catch {open {| /bin/cat >/dev/null}} message options}
check {TCL OPERATION EXEC BADREDIRECT} {dict get $options -errorcode}
check 1 {catch {open {| /xtl-test-nonexistent-program}} message options}
check {POSIX ENOENT} {lrange [dict get $options -errorcode] 0 1}

# Readable events still reach the remaining end after a write half-close.
set ch [open {| /bin/cat} r+]
fconfigure $ch -blocking 0
fileevent $ch readable {set pipeline_result [read $ch]; fileevent $ch readable {}}
puts -nonewline $ch stream
close $ch write
set watchdog [after 5000 {set pipeline_result timeout}]
vwait pipeline_result
after cancel $watchdog
check stream {set pipeline_result}
close $ch

# Closing stdin must not cancel an active copy of the child's stdout.
proc pipeline_copy_done {args} {set ::pipeline_copy_result $args}
set ch [open {| /bin/cat} r+]
set dest [open $pipeline_file w+]
chan copy $ch $dest -command pipeline_copy_done
puts $ch copied
close $ch write
set watchdog [after 5000 {set pipeline_copy_result timeout}]
vwait pipeline_copy_result
after cancel $watchdog
check 7 {set pipeline_copy_result}
seek $dest 0
check "copied\n" {read $dest}
close $dest
close $ch

lassign [chan pipe] er ew
fconfigure $er -blocking 0
check 1 {catch {fileevent $er writable {set bad 1}}}
fileevent $er readable {set event_result [read $er]; chan event $er readable {}}
check {set event_result [read $er]; chan event $er readable {}} {chan event $er readable}
puts -nonewline $ew xyz
flush $ew
vwait event_result
check xyz {set event_result}
check {} {fileevent $er readable}
close $er
close $ew

set path xtl-channels-test.tmp
set ch [open $path w+]
puts $ch "first"
chan puts -nonewline $ch "second"
flush $ch
check 12 {tell $ch}
seek $ch 0 start
check first {gets $ch}
check 6 {gets $ch line}
check second {set line}
check 1 {eof $ch}
check -1 {gets $ch line}
check {} {set line}
chan seek $ch 0
check fir {read $ch 3}
check 3 {chan tell $ch}
check "st\nsecond" {read -nonewline $ch}
chan close $ch
check 1 {catch {read $ch}}

set ch [open $path w]
check 1 {catch {read $ch}}
close $ch

set ch [open $path w+]
puts -nonewline $ch "é😀x\n"
seek $ch 0
check é {read $ch 1}
check 😀 {read $ch 1}
check 1 {gets $ch line}
check x {set line}
close $ch

set ch [open $path wb]
puts -nonewline $ch "a\r\nb\rc"
close $ch
set ch [open $path r]
check a {gets $ch}
check b {gets $ch}
check c {gets $ch}
close $ch
set ch [open $path r]
check 1 {catch {puts $ch x}}
check 1 {catch {seek $ch 0 sideways}}
close $ch

set ch [open $path wb]
puts -nonewline $ch "abc"
close $ch
set ch [open $path rb]
check iso8859-1 {fconfigure $ch -encoding}
check ab {chan read $ch 2}
check c {read $ch}
check 1 {eof $ch}
seek $ch 0
check 0 {eof $ch}
close $ch

set dst xtl-channels-copy.tmp
set ch [open $path w+]
chan configure $ch -translation {crlf crlf}
check {crlf crlf} {dict get [chan configure $ch] -translation}
check 0 {chan isbinary $ch}
puts -nonewline $ch "é\n😀x\n"
chan seek $ch 0 s
check "é\n" {chan read $ch 2}
check 4 {chan tell $ch}

set out [open $dst w+]
chan configure $out -translation {lf cr}
check 2 {chan copy $ch $out -size 2}
check 1 {fcopy $ch $out}
check 1 {chan eof $ch}
check 1 {catch {chan copy $ch $out -unknown value}}
chan seek $out 0
check "😀x\r" {chan read $out}
chan seek $out 4
chan truncate $out
check 4 {file size $dst}
chan truncate $out 2
check 2 {file size $dst}
check 1 {catch {chan truncate $out -1}}
chan close $out
check 1 {catch {chan read $out}}
close $ch

set in [open $path wb]
puts -nonewline $in [binary format H* 006162ff0d0a]
close $in write
set in [open $path rb]
set out [open $dst w+b]
check 1 {chan isbinary $in}
check 1 {chan isbinary $out}
check 0 {fcopy $in $out -size 0}
check 3 {chan copy $in $out -size 3}
check 3 {fcopy $in $out -size -1}
seek $out 0
check 006162ff0d0a {binary encode hex [read $out]}
check 1 {catch {chan truncate $in}}
close $in read
close $out

set in [open $path rb]
fconfigure $in -translation auto
check 0 {chan isbinary $in}
check 006162ff0a {binary encode hex [read $in]}
close $in

set in [open $path a+b]
check 6 {tell $in}
check {} {read $in}
puts -nonewline $in z
seek $in 0
check 006162ff0d0a7a {binary encode hex [read $in]}
close $in

# Output buffering and channel offsets survive option queries and read-ahead.
set ch [open $path {RDWR CREAT TRUNC BINARY}]
fconfigure $ch -buffering full -buffersize 8
puts -nonewline $ch abcd
check 4 {chan pending output $ch}
check 0 {file size $path}
check 4 {tell $ch}
flush $ch
check 0 {chan pending output $ch}
check 4 {file size $path}
seek $ch 0
check a {read $ch 1}
check 3 {chan pending input $ch}
check 1 {tell $ch}
puts -nonewline $ch X
seek $ch 0
check aXcd {read $ch}
check 1 {eof $ch}
check 4 {tell $ch}
check 1 {eof $ch}
close $ch

# Nonblocking gets must leave an incomplete line (and split CRLF) intact.
lassign [chan pipe] in writer
fconfigure $in -blocking 0 -translation crlf
fconfigure $writer -translation binary -buffering none
puts -nonewline $writer "one\r"
check -1 {gets $in line}
check {} {set line}
check 1 {fblocked $in}
check 0 {eof $in}
puts -nonewline $writer "\ntwo"
check 3 {chan gets $in line}
check one {set line}
check -1 {gets $in line}
close $writer
check two {gets $in}
check 1 {eof $in}
close $in

# Background copies hold the appropriate channel directions and complete in
# the event loop; the callback can start a second copy using the same handles.
proc copy_first {in out count} {
    set ::firstCopy $count
    chan copy $in $out -command copy_second
}
proc copy_second {args} {set ::copyDone $args}
set in [open $path rb]
set out [open $dst w+b]
fconfigure $out -buffering line
check {} {chan copy $in $out -size 2 -command [list copy_first $in $out]}
check 0 {info exists copyDone}
check 1 {catch {read $in 1}}
check 1 {catch {puts $out invalid}}
check 1 {catch {fconfigure $out -blocking 0}}
set watchdog [after 1000 {set copyDone timeout}]
vwait copyDone
after cancel $watchdog
check 2 {set firstCopy}
check 2 {set copyDone}
check 1 {fconfigure $in -blocking}
check line {fconfigure $out -buffering}
seek $out 0
check aXcd {read $out}
close $in
close $out

# update can drain a transfer that spans several internal buffers without
# waiting for a future timer when both files are ready.
set in [open $path w+b]
puts -nonewline $in [string repeat z 10000]
seek $in 0
set out [open $dst wb]
unset copyDone
chan copy $in $out -command copy_second
update
check 10000 {set copyDone}
check 10000 {file size $dst}
close $in
close $out

# Transfer across a pipe has to yield while waiting for a delayed producer.
lassign [chan pipe] in writer
set out [open $dst w+b]
fconfigure $in -translation binary
fconfigure $writer -translation binary -buffering none
unset copyDone
check {} {fcopy $in $out -command copy_second}
after 5 [list puts -nonewline $writer "A\0B"]
after 10 [list close $writer]
set watchdog [after 1000 {set copyDone timeout}]
vwait copyDone
after cancel $watchdog
check 3 {set copyDone}
seek $out 0
check 410042 {binary encode hex [read $out]}
close $in
close $out

# Closing either endpoint cancels a callback even on a zero-length transfer.
foreach which {input output} {
    set in [open $path rb]
    set out [open $dst wb]
    unset -nocomplain copyDone
    check {} {chan copy $in $out -size 0 -command copy_second}
    if {$which eq "input"} {close $in; close $out} else {close $out; close $in}
    update
    check 0 {info exists copyDone}
}
set in [open $path rb]
set out [open $dst wb]
check {} {fcopy $in $out -size 0 -command copy_second}
check 0 {info exists copyDone}
update
check 0 {set copyDone}
close $in
close $out

# Strict encoding errors report the prefix already copied and leave the
# offending input available after a profile change.
set writer [open $path wb]
puts -nonewline $writer [binary format H* 61ff62]
close $writer
set in [open $path r]
set out [open $dst w+]
unset copyDone
check {} {chan copy $in $out -command copy_second}
set watchdog [after 1000 {set copyDone timeout}]
vwait copyDone
after cancel $watchdog
check 2 {llength $copyDone}
check 1 {lindex $copyDone 0}
check 1 {tell $in}
check 1 {tell $out}
fconfigure $in -profile replace
check "\ufffdb" {read $in}
close $in
close $out
