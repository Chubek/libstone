#!/usr/bin/env perl
# -*- Mode: Perl -*-
#
# gen_domainlets.pl - generate Tilly domainlet modules from declarative specs.
#
# A domainlet is a small, build-generated form library imported as
# `domainlets.<name>`.  Specs live in domainlet-src/<name>.domain (JSON):
#
#   {
#     "schema": 1,
#     "name": "geometry",
#     "description": "Plane geometry helpers",
#     "constants": { "Pi": 3.141592653589793 },
#     "forms": {
#       "RectArea": {
#         "doc": "width * height",
#         "args": { "width": "number", "height": "number" },
#         "result": "width * height"
#       },
#       "Upper": { "raw": true, "result": "string.upper(payload)" }
#     }
#   }
#
# The generator writes domainlets/<name>.lua and domainlets/index.json.  The
# output is a normal Tilly form module: `forms`, `options` and a `lower`
# function that returns a closure over the form's arguments.
#
# `result` is a trusted Lua expression evaluated inside that closure.  Named
# arguments and constants are bound as locals; `payload` is bound when
# `"raw": true`.  A string argument that names a Tilly binding is resolved from
# the runtime environment (see `resolve` in the generated module).
#
# Only Perl core modules are used.

use strict;
use warnings;

use Cwd qw(abs_path);
use File::Basename qw(basename dirname);
use File::Spec;
use File::Temp qw(tempdir tempfile);
use Digest::SHA qw(sha256_hex);
use Getopt::Long qw(GetOptions);
use JSON::PP ();

my $VERSION = '1.0.0';
my $GENERATOR = "scripts/gen_domainlets.pl $VERSION";

my ($source_dir, $output_dir, $quiet, $help, $kernel_manifest, $cephyr);
GetOptions(
    'source=s' => \$source_dir,
    'output=s' => \$output_dir,
    'kernel-manifest=s' => \$kernel_manifest,
    'cephyr=s' => \$cephyr,
    'quiet'    => \$quiet,
    'help|h'   => \$help,
) or do { usage(1); };
usage(0) if $help;

my $script = abs_path(__FILE__);
my $tilly = dirname(dirname($script));
$source_dir ||= File::Spec->catdir($tilly, 'domainlet-src');
$output_dir ||= File::Spec->catdir($tilly, 'domainlets');

sub usage {
    my ($code) = @_;
    my $fh = $code ? *STDERR : *STDOUT;
    print {$fh} <<"USAGE";
usage: $0 [--source DIR] [--output DIR] [--kernel-manifest FILE] [--cephyr PATH] [--quiet]

  --source DIR           directory of <name>.domain JSON specs
  --output DIR           directory for generated <name>.lua and index.json
  --kernel-manifest FILE declare C kernels to extract and build (sscripts/kernel_domainlet.py)
  --cephyr PATH          Cephyr driver used for --kernel-manifest
USAGE
    exit($code);
}

sub fail {
    my ($message) = @_;
    print STDERR "gen_domainlets: $message\n";
    exit 1;
}

sub read_json {
    my ($path) = @_;
    open my $fh, '<', $path or fail("$path: $!");
    local $/;
    my $text = <$fh>;
    close $fh;
    my $data = eval { JSON::PP->new->decode($text) };
    fail("$path: invalid JSON: $@") unless defined $data;
    return $data;
}

sub write_atomic {
    my ($path, $content) = @_;
    if (-f $path) {
        open my $existing, '<', $path or fail("$path: $!");
        local $/;
        my $current = <$existing>;
        close $existing;
        return if defined($current) && $current eq $content;
    }
    my ($fh, $tmp) = tempfile("$path.XXXXXXXX", UNLINK => 1);
    chmod(0666 & ~umask(), $tmp) or fail("$tmp: $!");
    print {$fh} $content;
    close $fh or fail("$tmp: $!");
    rename $tmp, $path or fail("rename $tmp -> $path: $!");
}

sub lua_string {
    my ($value) = @_;
    $value = '' unless defined $value;
    $value =~ s/\\/\\\\/g;
    $value =~ s/"/\\"/g;
    $value =~ s/\n/\\n/g;
    $value =~ s/\r/\\r/g;
    $value =~ s/\t/\\t/g;
    return '"' . $value . '"';
}

sub lua_literal {
    my ($value) = @_;
    return 'true'  if JSON::PP::is_bool($value) && $value;
    return 'false' if JSON::PP::is_bool($value) && !$value;
    return sprintf('%.17g', $value)
        if defined($value) && !ref($value)
        && $value =~ /^-?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?$/;
    return lua_string($value);
}

sub identifier {
    my ($value) = @_;
    return defined($value) && $value =~ /^[A-Za-z_][A-Za-z0-9_]*$/;
}

sub validate_spec {
    my ($path, $spec) = @_;
    fail("$path: spec must be a JSON object") unless ref($spec) eq 'HASH';
    my $schema = $spec->{schema};
    fail("$path: unsupported schema (expected 1)") unless defined($schema) && $schema == 1;
    my $name = $spec->{name};
    fail("$path: missing or invalid name") unless defined($name) && $name =~ /^[a-z][a-z0-9_]*$/;
    fail("$path: description must be a string") if defined($spec->{description}) && ref($spec->{description});
    my $constants = $spec->{constants} || {};
    fail("$path: constants must be an object") unless ref($constants) eq 'HASH';
    for my $key (sort keys %$constants) {
        fail("$path: invalid constant name '$key'") unless identifier($key);
        my $value = $constants->{$key};
        fail("$path: constant '$key' must be a scalar") if ref($value);
        fail("$path: constant '$key' must not be null") unless defined($value);
    }
    my $forms = $spec->{forms} || {};
    fail("$path: forms must be an object") unless ref($forms) eq 'HASH';
    for my $name (sort keys %$forms) {
        fail("$path: form '$name' collides with a constant of the same name")
            if exists $constants->{$name};
    }
    for my $form (sort keys %$forms) {
        fail("$path: invalid form name '$form'") unless identifier($form);
        my $body = $forms->{$form};
        fail("$path: form '$form' must be an object") unless ref($body) eq 'HASH';
        fail("$path: form '$form' does not support body forms") if $body->{body};
        my $args = $body->{args} || {};
        fail("$path: form '$form' args must be an object") unless ref($args) eq 'HASH';
        for my $arg (sort keys %$args) {
            fail("$path: form '$form' has invalid argument '$arg'") unless identifier($arg);
            my $type = $args->{$arg};
            fail("$path: form '$form' argument '$arg' has invalid type")
                unless defined($type) && $type =~ /^(?:number|string|boolean|expression)$/;
        }
        fail("$path: form '$form' requires a result") unless exists $body->{result};
        fail("$path: form '$form' result must be a string")
            if ref($body->{result}) || !defined($body->{result});
    }
    return ($name, $constants, $forms);
}

sub render_module {
    my ($source_rel, $name, $description, $constants, $forms) = @_;
    my @constant_names = sort keys %$constants;
    my @form_names = sort keys %$forms;

    my $out = "-- Generated by $GENERATOR from $source_rel.\n";
    $out .= "-- DO NOT EDIT.  Change the .domain spec and rebuild.\n";
    $out .= "local domainlet = {\n";
    $out .= "  name = " . lua_string($name) . ",\n";
    $out .= "  description = " . lua_string($description) . ",\n";
    $out .= "}\n";
    $out .= "local constants = {\n";
    for my $constant (@constant_names) {
        $out .= "  " . $constant . " = " . lua_literal($constants->{$constant}) . ",\n";
    }
    $out .= "}\n";
    $out .= "local function argument(f, name)\n";
    $out .= "  local value = f.a[name]\n";
    $out .= "  assert(value ~= nil, " . lua_string($name . ": missing argument ") . " .. name)\n";
    $out .= "  return value\n";
    $out .= "end\n";
    $out .= "local function resolve(value, env)\n";
    $out .= "  if type(value) == \"string\" and env ~= nil and env[value] ~= nil then\n";
    $out .= "    return env[value]\n";
    $out .= "  end\n";
    $out .= "  return value\n";
    $out .= "end\n";
    $out .= "return {\n";
    $out .= "  domainlet = domainlet,\n";
    $out .= "  forms = {\n";
    for my $form (@form_names) {
        $out .= "    [" . lua_string($form) . "] = true,\n";
    }
    for my $constant (@constant_names) {
        $out .= "    " . $constant . " = true,\n";
    }
    $out .= "  },\n";
    $out .= "  options = {\n";
    for my $form (@form_names) {
        my @args = sort keys %{ $forms->{$form}{args} || {} };
        next unless @args;
        $out .= "    [" . lua_string($form) . "] = { ";
        $out .= join(', ', map { $_ . ' = ' . lua_string($forms->{$form}{args}{$_}) } @args);
        $out .= " },\n";
    }
    $out .= "  },\n";
    $out .= "  lower = function(f)\n";
    for my $constant (@constant_names) {
        $out .= "    local " . $constant . " = constants." . $constant . "\n";
    }
    for my $form (@form_names) {
        my $body = $forms->{$form};
        my @args = sort keys %{ $body->{args} || {} };
        $out .= "    if f.op == " . lua_string($form) . " then\n";
        $out .= "      return function(env)\n";
        $out .= "        local payload = f.raw\n" if $body->{raw};
        for my $arg (@args) {
            $out .= "        local " . $arg . " = resolve(argument(f, "
                  . lua_string($arg) . "), env)\n";
        }
        $out .= "        return (" . $body->{result} . ")\n";
        $out .= "      end\n";
        $out .= "    end\n";
    }
    for my $constant (@constant_names) {
        $out .= "    if f.op == " . lua_string($constant) . " then\n";
        $out .= "      return function(env) return constants." . $constant . " end\n";
        $out .= "    end\n";
    }
    $out .= "    error(" . lua_string("domainlet $name: unknown form ") . " .. tostring(f.op))\n";
    $out .= "  end,\n";
    $out .= "}\n";
    return $out;
}

# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

fail("source directory not found: $source_dir") unless -d $source_dir;
mkdir $output_dir unless -d $output_dir;
fail("output directory not found: $output_dir") unless -d $output_dir;

opendir my $spec_dir, $source_dir or fail("$source_dir: $!");
my @specs = sort map { File::Spec->catfile($source_dir, $_) }
            grep { /\.domain\z/ } readdir $spec_dir;
closedir $spec_dir;
my @validated;
my %generated;
# Validate every spec before writing anything, so a broken spec cannot leave a
# half-updated output directory behind.
for my $path (@specs) {
    my $spec = read_json($path);
    fail("$path: unexpected 'kernel' section; declare C kernels in the kernel manifest")
        if ref($spec) eq 'HASH' && exists $spec->{kernel};
    my ($name, $constants, $forms) = validate_spec($path, $spec);
    fail("duplicate domainlet name '$name'") if $generated{$name}++;
    my $source_rel = File::Spec->abs2rel($path, $tilly);
    $source_rel =~ s{\\}{/}g;
    push @validated, {
        path        => $path,
        name        => $name,
        description => $spec->{description} || '',
        source      => $source_rel,
        constants   => $constants,
        forms       => $forms,
    };
}
my @index;
for my $item (@validated) {
    my $module_rel = "domainlets/$item->{name}.lua";
    my $module_path = File::Spec->catfile($output_dir, "$item->{name}.lua");
    my $module = render_module($item->{source}, $item->{name}, $item->{description},
                               $item->{constants}, $item->{forms});
    write_atomic($module_path, $module);
    push @index, {
        name        => $item->{name},
        description => $item->{description},
        source      => $item->{source},
        module      => $module_rel,
        sha256      => sha256_hex($module),
        forms       => [ sort(keys %{ $item->{forms} }, keys %{ $item->{constants} }) ],
    };
    print "gen_domainlets: $item->{name} -> $module_rel\n" unless $quiet;
}

# Declared C kernels go through one pipeline script: Cephyr extracts the
# declarations, the host compiler builds a typed adapter, and the script
# writes the spec, the adapter and the form module.
if ($kernel_manifest) {
    fail("kernel manifest not found: $kernel_manifest") unless -f $kernel_manifest;
    my @command = ('python3', '-B', "$tilly/sscripts/kernel_domainlet.py",
                   '--manifest', $kernel_manifest,
                   '--output', $output_dir,
                   '--previous', File::Spec->catfile($output_dir, 'index.json'));
    push @command, ('--cephyr', $cephyr) if defined $cephyr && length $cephyr;
    push @command, '--quiet' if $quiet;
    my $json = do {
        open my $pipe, '-|', @command
            or fail("cannot start sscripts/kernel_domainlet.py: $!");
        local $/;
        my $text = <$pipe>;
        close $pipe or fail("kernel domainlet pipeline failed");
        $text;
    };
    my $result = eval { JSON::PP->new->decode($json) };
    fail("kernel domainlet pipeline returned invalid JSON") unless ref($result) eq 'HASH';
    for my $module (@{ $result->{modules} || [] }) {
        my $name = $module->{name};
        fail("duplicate domainlet name '$name'") if $generated{$name}++;
        my $path = File::Spec->catfile($output_dir, $module->{module});
        open my $fh, '<', $path or fail("$path: $!");
        local $/;
        my $text = <$fh>;
        close $fh;
        push @index, {
            name        => $name,
            kind        => 'kernel',
            description => $module->{description},
            source      => $module->{source},
            module      => "domainlets/$name.lua",
            spec        => $module->{spec},
            adapter     => $module->{adapter},
            sha256      => sha256_hex($text),
            forms       => $module->{forms},
        };
        print "gen_domainlets: $name -> domainlets/$name.lua (native)\n" unless $quiet;
    }
}

# Remove modules generated by a previous run whose spec disappeared.
my $index_path = File::Spec->catfile($output_dir, 'index.json');
my $previous = {};
if (-f $index_path) {
    open my $old_fh, '<', $index_path or fail("$index_path: $!");
    local $/;
    my $old_text = <$old_fh>;
    close $old_fh;
    my $old = eval { JSON::PP->new->decode($old_text) };
    if (ref($old) eq 'HASH' && ref($old->{domainlets}) eq 'ARRAY') {
        $previous->{$_->{name}} = 1 for @{ $old->{domainlets} };
    }
}
for my $name (sort keys %$previous) {
    next if $generated{$name};
    my $stale = File::Spec->catfile($output_dir, "$name.lua");
    next unless -f $stale;
    open my $fh, '<', $stale or next;
    my $first = <$fh>;
    close $fh;
    next unless defined($first) && $first =~ /^-- Generated by .*gen_domainlets\.pl/;
    unlink $stale or fail("$stale: $!");
    print "gen_domainlets: removed stale $name.lua\n" unless $quiet;
}

my $index = {
    schema    => 1,
    generator => $GENERATOR,
    count     => scalar @index,
    domainlets => \@index,
};
my $json = JSON::PP->new->canonical->pretty->encode($index);
$json =~ s/\n+\z/\n/;
write_atomic($index_path, $json);
print "gen_domainlets: " . scalar(@index) . " domainlet(s) in $output_dir\n" unless $quiet;
exit 0;
