#!/usr/bin/env perl
# SynthML convenience wrapper.  Without --translate this is exactly
# llsynth.pl with --altsyn added; with --translate it emits .llsynth text.
use strict;
use warnings;
use FindBin qw($RealBin);
use File::Spec;
use Cwd qw(abs_path);

our $VERSION = '0.1.0';

sub find_synthml_tool {
    my $env = $ENV{SYNTHML};
    return $env if defined $env && length $env;
    my @candidates = (
        "$RealBin/../../../build/llsynth-alt/synthml",
        "$RealBin/../../../build/llsynth-alt/bin/synthml",
        "$RealBin/../../../build/altsyn/synthml",
        "$RealBin/../../../build/altsyn/bin/synthml",
        "$RealBin/../../../build/synthml/synthml",
        "$RealBin/../../../build/synthml/bin/synthml",
        "$RealBin/../../../build/asdl-synthml/synthml",
    );
    push @candidates, glob("$RealBin/../../../build/*/synthml");
    push @candidates, glob("$RealBin/../../../build/*/bin/synthml");
    push @candidates, glob("$RealBin/../../../build/*/altsyn/synthml");
    push @candidates, glob("$RealBin/../../../build/*/altsyn/bin/synthml");
    for my $candidate (@candidates) {
        next unless defined $candidate && length $candidate && -f $candidate && -x $candidate;
        return $candidate;
    }
    for my $dir (File::Spec->path) {
        next unless defined $dir && length $dir;
        my $candidate = File::Spec->catfile($dir, 'synthml');
        return $candidate if -f $candidate && -x $candidate;
    }
    return undef;
}

sub usage {
    my ($status) = @_;
    print <<'TXT';
Usage: synthml.pl [llsynth options] FILE.synthml
       synthml.pl --translate FILE|- [-o FILE] [--check]
       synthml.pl --version

Translate SynthML into LLSynth and compile it in one step.  All ordinary
options are forwarded to llsynth.pl with --altsyn enabled.

  --translate FILE|-   only print or write the translated .llsynth source
  -o, --output FILE    destination for --translate (default: stdout)
  --check              validate the translated specification instead of writing
  --version            print the wrapper version
  --help               print this help
TXT
    exit $status;
}

my @args = @ARGV;
my ($translate, $translate_input, $translate_output, $translate_check);
my @forward;
for (my $i = 0; $i < @args; $i++) {
    my $arg = $args[$i];
    if ($arg eq '--translate' || $arg =~ /^--translate=(.*)$/s) {
        $translate = 1;
        if ($arg =~ /^--translate=(.*)$/s) {
            $translate_input = $1;
        } else {
            $translate_input = $args[++$i];
        }
        next;
    }
    if ($translate && ($arg eq '-o' || $arg eq '--output')) {
        $translate_output = $args[++$i];
        next;
    }
    if ($translate && $arg eq '--check') {
        $translate_check = 1;
        next;
    }
    push @forward, $arg;
}
if (defined $translate) {
    usage(2) if !defined $translate_input || $translate_input eq '';
    my $tool = find_synthml_tool();
    defined $tool or die "synthml.pl: SynthML translator not found; build it with: cmake -S cornerstone/LLSynth/altsyn -B build/llsynth-alt && cmake --build build/llsynth-alt --parallel\n";
    my @command = ($tool, '--emit-llsynth', defined $translate_output ? $translate_output : '-', $translate_input);
    if ($translate_check) {
        # The translator's --check mode validates without producing text.
        @command = ($tool, '--check', $translate_input);
    }
    exec @command;
    exit 1;
}
if (grep { $_ eq '--version' } @forward) {
    print "synthml.pl $VERSION\n";
    exit 0;
}
if (grep { $_ eq '--help' || $_ eq '-?' } @forward) {
    usage(0);
}
my $has_alt = grep { $_ eq '--altsyn' } @forward;
unshift @forward, '--altsyn' unless $has_alt;
exec $^X, "$RealBin/llsynth.pl", @forward;
exit 1;
