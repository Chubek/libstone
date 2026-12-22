package NeoTMG::MuLL;
use strict;
use warnings;
use B qw(svref_2object SVp_IOK SVp_NOK SVp_POK);
use File::Temp qw(tempfile);
use IPC::Open3 qw(open3);
use JSON::PP ();

sub count {
    my ($length)=@_;
    die "MuLL: field exceeds the bridge size limit\n" if $length > 0xffffffff;
    return pack('N',$length);
}

sub field {
    my ($text)=@_;
    utf8::encode($text) if utf8::is_utf8($text);
    return count(length($text)).$text;
}

sub model_value {
    my ($value,$depth)=@_;
    die "MuLL: model nesting limit exceeded\n" if $depth > 256;
    return 'z' unless defined $value;
    my $ref=ref($value);
    if ($ref eq 'ARRAY') {
        return 'a'.count(scalar @$value).join('',map { model_value($_,$depth+1) } @$value);
    }
    if ($ref eq 'HASH') {
        return 'o'.count(scalar keys %$value).join('',map {
            field($_).model_value($value->{$_},$depth+1)
        } sort keys %$value);
    }
    return $value ? 't' : 'f' if JSON::PP::is_bool($value);
    die "MuLL: unsupported model value $ref\n" if $ref;
    my $flags=svref_2object(\$value)->FLAGS;
    # Match JSON::PP scalar typing without re-encoding model byte strings.
    return 'n'.pack('d>',$value) if ($flags & (SVp_IOK | SVp_NOK)) && !($flags & SVp_POK);
    return 's'.field($value);
}

sub script {
    my ($sdk,$path,$artifact)=@_;
    die "MuLL: expected a script path\n" unless defined $path && length $path;
    die "MuLL $path: expected artifact data and kind strings\n"
        unless ref($artifact) eq 'HASH' && defined $artifact->{data} && defined $artifact->{kind}
            && !ref($artifact->{data}) && !ref($artifact->{kind});
    my $cmd=$ENV{NEOTMG_MULL}//"$sdk->{root}/build/neo-mull";
    my ($input)=tempfile(UNLINK=>1);
    my ($errors)=tempfile(UNLINK=>1);
    binmode $input,':raw' or die "MuLL input: $!\n";
    binmode $errors,':raw' or die "MuLL diagnostics: $!\n";
    print {$input} 'NTM2',field($artifact->{data}),field($artifact->{kind}),
        model_value($artifact->{model},0) or die "MuLL input: $!\n";
    seek($input,0,0) or die "MuLL input: $!\n";

    # Seekable input and diagnostics avoid blocking while draining stdout.
    my $output;
    my $pid=eval { open3(['&',$input],$output,['&',$errors],$cmd,$path) };
    die "MuLL $path: $@" if $@;
    binmode $output,':raw' or die "MuLL output: $!\n";
    local $/;
    my $data=<$output>//'';
    close $output;
    my $done;
    do { $done=waitpid($pid,0) } while $done == -1 && $!{EINTR};
    die "MuLL $path: waitpid: $!\n" if $done == -1;
    my $status=$?;
    seek($errors,0,0) or die "MuLL diagnostics: $!\n";
    my $diagnostics=<$errors>//'';
    if ($status) {
        die $diagnostics if length $diagnostics;
        my $reason=$status & 127 ? 'signal '.($status & 127) : 'exit '.($status >> 8);
        die "MuLL $path: bridge failed ($reason)\n";
    }
    print STDERR $diagnostics if length $diagnostics;
    return $data;
}

1;
