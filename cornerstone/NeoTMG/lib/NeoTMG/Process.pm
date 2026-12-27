package NeoTMG::Process;
use strict;
use warnings;
use File::Temp qw(tempfile);
use IO::Select ();
use POSIX qw(WNOHANG _exit setpgid);
use Time::HiRes qw(clock_gettime CLOCK_MONOTONIC sleep);
use bytes ();

# Bounded synchronous command execution for trusted POSIX toolchains.
# No shell; seekable input avoids deadlock if a child writes before reading.
# A process group allows ordinary descendants to be stopped on a limit.
# This is not a sandbox (a program may change process group, fork, or write
# files itself). The limits bound host-managed transport, not child memory.
sub _limit {
    my ($value,$name,$default,$integer)=@_;
    $value=$ENV{$name}//$default unless defined $value;
    die "$name must be a positive finite ".($integer?'integer':'number')."\n"
        unless !ref($value) && $value=~($integer?qr/\A[0-9]+\z/:qr/\A[0-9]+(?:\.[0-9]+)?\z/)
            && $value>0 && $value<=2**31-1;
    return 0+$value;
}
sub run {
    my ($input,$cmd,%opt)=@_;
    die "missing executable\n" unless ref($cmd) eq 'ARRAY' && @$cmd && length($cmd->[0]//'');
    die "invalid executable argument\n" if grep {!defined($_)||ref($_)||index($_,"\0")>=0} @$cmd;
    my $max_input=_limit($opt{max_input},'NEOTMG_MAX_PROCESS_INPUT',64*1024*1024,1);
    my $max_output=_limit($opt{max_output},'NEOTMG_MAX_PROCESS_OUTPUT',64*1024*1024,1);
    my $timeout=_limit($opt{timeout},'NEOTMG_PROCESS_TIMEOUT',30,0);
    die "$cmd->[0]: process input limit exceeded\n" if bytes::length($input)>$max_input;
    my ($in)=tempfile(UNLINK=>1);
    binmode $in,':raw' or die "process input: $!\n";
    print {$in} $input or die "process input: $!\n";
    seek($in,0,0) or die "process input: $!\n";
    pipe my $out, my $out_w or die "stdout pipe: $!\n";
    pipe my $err, my $err_w or die "stderr pipe: $!\n";
    binmode $_,':raw' or die "process pipe: $!\n" for ($out,$out_w,$err,$err_w);

    my $pid=fork();
    die "fork: $!\n" unless defined $pid;
    unless ($pid) {
        close $out; close $err;
        # On setup errors use the pre-opened stderr pipe and bypass destructors
        # (especially those managing parent temporary files).
        my $fail=sub {
            my ($message)=@_;
            print {$err_w} "$cmd->[0]: $message\n";
            close $err_w;
            _exit(127);
        };
        defined(setpgid(0,0)) or $fail->("setpgid: $!");
        open STDIN,'<&',$in or $fail->("stdin: $!");
        open STDOUT,'>&',$out_w or $fail->("stdout: $!");
        open STDERR,'>&',$err_w or $fail->("stderr: $!");
        close $in; close $out_w; close $err_w;
        exec {$cmd->[0]} @$cmd or do { print STDERR "$cmd->[0]: $!\n"; _exit(127) };
    }
    close $in; close $out_w; close $err_w;
    # Also establish the group from the parent to close the fork/exec race.
    setpgid($pid,$pid);
    my $selector=IO::Select->new($out,$err);
    my $out_fd=fileno($out);
    my ($data,$diagnostics,$status)=('','',undef);
    my $deadline=clock_gettime(CLOCK_MONOTONIC)+$timeout;
    my $ok=eval {
        while ($selector->count || !defined $status) {
            my $remaining=$deadline-clock_gettime(CLOCK_MONOTONIC);
            die "$cmd->[0]: process timeout exceeded\n" unless $remaining>0;
            unless (defined $status) {
                my $done=waitpid($pid,WNOHANG);
                if ($done==$pid) { $status=$? }
                elsif ($done==-1 && !$!{EINTR}) { die "$cmd->[0]: waitpid: $!\n" }
            }
            my $interval=$remaining<0.05?$remaining:0.05;
            unless ($selector->count) { sleep($interval) unless defined $status; next }
            for my $fd ($selector->can_read($interval)) {
                my $n=sysread($fd,my $chunk,65536);
                if (!defined $n) {
                    next if $!{EINTR} || $!{EAGAIN};
                    die "$cmd->[0]: read process output: $!\n";
                }
                if (!$n) { $selector->remove($fd); close $fd; next }
                my $is_out=fileno($fd)==$out_fd;
                my $dest=$is_out?\$data:\$diagnostics;
                die "$cmd->[0]: ".($is_out?'stdout':'stderr')." output limit exceeded\n"
                    if $n>$max_output-bytes::length($$dest);
                $$dest.=$chunk;
            }
        }
        1;
    };
    my $failure=$@;
    if (!$ok) {
        close $_ for $selector->handles;
        # Terminate both the leader and normal descendants. A quick KILL
        # avoids a child trapping TERM and never releasing the caller.
        kill 'TERM',-$pid;
        kill 'TERM',$pid unless defined $status;
        sleep(0.03);
        kill 'KILL',-$pid;
        unless (defined $status) {
            kill 'KILL',$pid;
            my $done;
            do { $done=waitpid($pid,0) } while $done==-1 && $!{EINTR};
        }
        die $failure;
    }
    return {data=>$data,diagnostics=>$diagnostics,status=>$status};
}
1;
