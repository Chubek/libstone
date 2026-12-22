use strict;
use warnings;
use File::Spec;
use File::Temp qw(tempdir);
use FindBin;
use IPC::Open3 qw(open3);
use Test::More;

my $root = "$FindBin::Bin/..";
my $examples = "$root/examples";
my $work = tempdir(CLEANUP => 1);
my $out = "$work/output files";

sub run {
    my $pid = open3(undef, my $output, undef, @_);
    local $/;
    my $text = <$output> // '';
    close $output;
    waitpid($pid, 0);
    return ($?, $text);
}

sub generate { return run($^X, "$root/generate.pl", @_); }

sub read_bytes {
    my ($path) = @_;
    open my $file, '<:raw', $path or die "$path: $!";
    local $/;
    return <$file> // '';
}

sub have {
    my ($command) = @_;
    return grep { -x File::Spec->catfile($_, $command) } File::Spec->path;
}

my ($status, $diagnostic) = generate("$examples/binding_catalog.neo", $out);
is($status, 0, 'generate default profiles from one interface') or diag $diagnostic;
for my $ext (qw(webidl wit proto d.ts)) {
    my $name = "binding_catalog.$ext";
    is(read_bytes("$out/$name"), read_bytes("$examples/reference/$name"), "$ext example is reproducible");
}

($status, $diagnostic) = generate("$examples/core_types.neo", $out, 'wasm-types');
is($status, 0, 'generate core WebAssembly type IDs') or diag $diagnostic;
is(read_bytes("$out/core_types.wat"), read_bytes("$examples/reference/core_types.wat"), 'WAT example is reproducible');

($status, $diagnostic) = generate("$examples/binding_catalog.neo", "$work/invalid set", 'webidl', 'wasm-types');
isnt($status, 0, 'record interface cannot be emitted as core function types');
like($diagnostic, qr/records require an interface target such as wit/, 'record error points to WIT');
ok(!-e "$work/invalid set", 'an unsupported target leaves no partial output');

my $strings = "$work/string result.neo";
open my $file, '>', $strings or die "$strings: $!";
print {$file} "module Messages; fn getMessage(): string;\n";
close $file or die "$strings: $!";
($status, $diagnostic) = generate($strings, $out, 'wasm-types');
isnt($status, 0, 'core numeric backend rejects string results');
like($diagnostic, qr/getMessage result uses 'string'/, 'unsupported scalar error identifies its use');

SKIP: {
    skip 'protoc is unavailable', 1 unless have('protoc');
    ($status, $diagnostic) = run('protoc', "--proto_path=$out",
        "--descriptor_set_out=$work/catalog.pb", 'binding_catalog.proto');
    is($status, 0, 'protoc accepts generated declarations') or diag $diagnostic;
}
SKIP: {
    skip 'wat2wasm is unavailable', 1 unless have('wat2wasm');
    ($status, $diagnostic) = run('wat2wasm', "$out/core_types.wat", '-o', "$work/types.wasm");
    is($status, 0, 'wat2wasm accepts generated type declarations') or diag $diagnostic;
}

done_testing;
