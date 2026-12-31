package LLSynth::Library::ArchIRGen;
use strict;
use warnings;
use File::Basename qw(dirname);
use File::Spec ();
use Digest::SHA qw(sha256_hex);
use JSON::PP ();

# Generator-time provider. Neither shell evaluation nor execution of
# emitted source is needed. The generated functions return exact text.
sub expand {
    my ($header, $body, $file, $line, $read) = @_;
    $header =~ /^\.archirgen\s+([A-Za-z_]\w*(?:-[A-Za-z_]\w*)*)(?:\s+from\s+"([^"\r\n]+)")?(?:\s+(pipeline))?$/
        or main::fail('expected .archirgen REPRESENTATION [from "PROFILE.arch"] [pipeline]', $file, $line);
    my ($representation,$source,$pipeline)=($1,$2,$3);
    my $root=File::Spec->rel2abs(File::Spec->catdir(dirname(__FILE__),qw(.. .. ..)));
    my $bridge=File::Spec->catfile($root,qw(archstone ArchML tools archml-llsynth));
    $read->($bridge);
    my @command=($ENV{LLSYNTH_PYTHON}//'python3',$bridge,'generate',$representation);
    push @command,File::Spec->rel2abs($source,dirname(File::Spec->rel2abs($file))) if defined $source;
    push @command,'--pipeline' if defined $pipeline;
    open my $child,'-|',@command or die "cannot start ArchML IR generator: $!\n";
    binmode $child,':raw';
    my $bytes='';
    while(1){
        my $n=read($child,my $chunk,65536);
        defined $n or die "cannot read IR generator response: $!\n";
        last if !$n;
        if(length($bytes)+$n>64*1024*1024){
            close $child;die "IR generator response limit\n";
        }
        $bytes.=$chunk;
    }
    close $child or die "ArchML IR generator failed (status $?)\n";
    my $json=JSON::PP->new->utf8->canonical->ascii;
    my $packet=$json->decode($bytes);
    ref($packet) eq 'HASH' && ref($packet->{files}) eq 'HASH' && ref($packet->{dependencies}) eq 'HASH'
        or die "invalid IR generator response\n";
    for my $p (sort keys %{$packet->{dependencies}}){
        my $actual=sha256_hex($read->($p));
        $actual eq $packet->{dependencies}{$p} or die "IR dependency changed during generation: $p\n";
    }
    my @out;
    my %seen;
    for my $entry (@$body){
        my ($raw,$origin,$ln)=@$entry;
        my $row=main::strip_ws($raw);
        next if !$row || $row =~ /^(?:#(?:\s|$)|\/\/)/;
        $row =~ /^\.artifact\s+([A-Za-z_]\w*)\s+"([A-Za-z_0-9.-]+(?:\/[A-Za-z_0-9.-]+)*)"$/
            or main::fail('expected .artifact FUNCTION "GENERATED-PATH"', $origin, $ln);
        my ($name,$path)=($1,$2);
        !$seen{$name}++ or main::fail("duplicate artifact function '$name'",$origin,$ln);
        exists $packet->{files}{$path} && !ref($packet->{files}{$path})
            or main::fail("IR generator did not emit '$path'",$origin,$ln);
        # JSON strings are valid LLSynth string literals, including escaped
        # newlines and surrogate pairs. UTF-8 bytes are not reinterpreted.
        push @out,".function $name() -> String",
                  "return ".$json->encode($packet->{files}{$path}).";",'.end';
    }
    @out or main::fail('empty .archirgen block',$file,$line);
    return join("\n",@out);
}

return {archirgen => \&expand};
