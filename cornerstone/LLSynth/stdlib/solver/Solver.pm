package LLSynth::Library::Solver;
use strict;
use warnings;
use Encode qw(decode encode FB_CROAK);
use Errno qw(EINTR);
use File::Temp qw(tempfile);
use IPC::Open3 qw(open3);
use JSON::PP ();

return {
    solve => sub {
        my ($header, $body) = @_;
        $header =~ /^\.solve\s+([A-Za-z_][A-Za-z_0-9]*)(?:\s+using\s+(headstone|z3|cvc5))?$/
            or die "expected .solve NAME [using headstone|z3|cvc5]\n";
        my ($name, $backend) = ($1, $2 // 'headstone');
        my $script = join "\n", (map { $_->[0] } @$body), '';
        my ($input) = tempfile(UNLINK => 1);
        my ($errors) = tempfile(UNLINK => 1);
        binmode $input, ':raw';
        print {$input} encode('UTF-8', $script, FB_CROAK)
            or die "could not write solver input: $!\n";
        seek $input, 0, 0 or die "could not rewind solver input: $!\n";

        my $output;
        my $pid = eval {
            open3('<&'.fileno($input), $output, '>&'.fileno($errors),
                  'llsynth-solver', $backend);
        };
        $pid or die "could not start llsynth-solver (put the Solver bridge's bin directory on PATH): $@";
        binmode $output, ':raw';
        local $/;
        my $transcript = <$output> // '';
        close $output;
        my $waited;
        do { $waited = waitpid($pid, 0) } while ($waited < 0 && $! == EINTR);
        $waited == $pid or die "could not wait for llsynth-solver: $!\n";
        my $status = $?;
        if ($status != 0) {
            seek $errors, 0, 0 or die "could not rewind solver diagnostics: $!\n";
            my $detail = <$errors> // '';
            chomp $detail;
            die length($detail) ? "$detail\n" : "llsynth-solver failed (wait status $status)\n";
        }

        $transcript = decode('UTF-8', $transcript, FB_CROAK);
        my $literal = JSON::PP->new->ascii->allow_nonref->encode($transcript);
        return ".function $name() -> String\nreturn $literal;\n.end\n";
    },
};
