#!/usr/bin/env perl
use strict;
use warnings;
use FindBin;
use lib "$FindBin::Bin/../../cornerstone/NeoTMG/lib";
use File::Basename qw(basename);
use File::Path qw(make_path);
use File::Spec;
use NeoTMG;

my $usage = <<'END';
Usage: perl generate.pl SOURCE.neo OUTPUT_DIR [TARGET ...]
Targets: webidl wit proto3 typescript python wasm-types
With no TARGET, emit webidl, wit, proto3, typescript and python.
END
if (@ARGV == 1 && $ARGV[0] eq '--help') {
    print $usage;
    exit 0;
}
die $usage if @ARGV < 2;
my ($source, $out_dir, @targets) = @ARGV;
my ($stem) = basename($source) =~ /\A(.+)\.neo\z/;
die "source filename must end in .neo\n" unless defined $stem;
die "output directory must not be empty\n" unless length $out_dir;

my %suffix = (webidl => 'webidl', wit => 'wit', proto3 => 'proto',
              typescript => 'd.ts', python => 'pyi', 'wasm-types' => 'wat');
@targets = qw(webidl wit proto3 typescript python) unless @targets;
my %seen;
for my $target (@targets) {
    die "unknown IDL target '$target'\n$usage" unless exists $suffix{$target};
    die "duplicate IDL target '$target'\n" if $seen{$target}++;
}

my $sdk = NeoTMG->new;
$sdk->load("$FindBin::Bin/../../cornerstone/NeoTMG/plugins/IDLGen/IDLGen.pl");
$sdk->load("$FindBin::Bin/PythonStubs.pl") if $seen{python};
$sdk->load("$FindBin::Bin/WasmTypes.pl") if $seen{'wasm-types'};
my $model = $sdk->call(generator => 'idlgen', NeoTMG::read_file($source), {target => 'json'})->{model};

# Render every selected profile before publishing any output.
my @artifacts = map { $sdk->call(generator => $_, $model) } @targets;
make_path($out_dir) unless -d $out_dir;
for my $i (0 .. $#targets) {
    my $path = File::Spec->catfile($out_dir, "$stem.$suffix{$targets[$i]}");
    $sdk->call(sink => file => $artifacts[$i], $path);
}
