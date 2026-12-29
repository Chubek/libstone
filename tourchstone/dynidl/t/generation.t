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
for my $ext (qw(webidl wit proto d.ts pyi)) {
    my $name = "binding_catalog.$ext";
    is(read_bytes("$out/$name"), read_bytes("$examples/reference/$name"), "$ext example is reproducible");
}

my $python_out = "$work/python only";
($status, $diagnostic) = generate("$examples/binding_catalog.neo", $python_out, 'python');
is($status, 0, 'generate Python stubs as an explicit target') or diag $diagnostic;
opendir my $python_dir, $python_out or die "$python_out: $!";
is_deeply([sort grep { !/^\.\.?\z/ } readdir $python_dir], ['binding_catalog.pyi'],
    'explicit Python target emits only the stub');
closedir $python_dir;

my $python_names = "$work/python_names.neo";
open my $python_source, '>', $python_names or die "$python_names: $!";
print {$python_source} <<'END';
module Shapes;
record Node { class: string; next: Leaf; }
record Leaf {}
fn describe(self: Node, self_: u64): f32;
END
close $python_source or die "$python_names: $!";
($status, $diagnostic) = generate($python_names, $out, 'python');
is($status, 0, 'generate Python stubs with names that need special handling') or diag $diagnostic;
my $python_text = read_bytes("$out/python_names.pyi");
like($python_text, qr/"class": str,\n\s+"next": "Leaf",/, 'record keys and forward types are preserved');
like($python_text, qr/def describe\(self, self__: Node, self_: int\) -> float: \.\.\./,
    'receiver collision is resolved without renaming the other parameter');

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
    skip 'python3 is unavailable', 2 unless have('python3');
    for my $stub ("$python_out/binding_catalog.pyi", "$out/python_names.pyi") {
        ($status, $diagnostic) = run('python3', '-c',
            'import pathlib, sys; p = pathlib.Path(sys.argv[1]); compile(p.read_bytes(), str(p), "exec")',
            $stub);
        is($status, 0, "Python accepts generated syntax in $stub") or diag $diagnostic;
    }
}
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
