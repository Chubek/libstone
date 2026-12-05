#!/usr/bin/env perl
# -*- Mode: Perl -*-
#
# sync_kernels.pl - keep Tilly's millstone kernel inventory in sync.
#
# millstone/kernels is a large, independently growing collection of MuLIB
# kernels (one mulib-*.h header per kernel).  Tilly binds a curated subset into
# its loadable shim, but it must still KNOW about every kernel that exists so
# that a newly added upstream kernel is not silently ignored.
#
# This script is the single source of truth for that knowledge.  It discovers
# every mulib-*.h header under millstone/kernels, records its implementation
# switch, its exported mulib_* functions and a proposed Tilly symbol name, and
# writes two checked-in artefacts:
#
#   commissary/tilly/kernels/registry.json   machine-readable inventory
#   commissary/tilly/src/kernel_inventory.h  C table compiled into the shim
#
# Modes
#   --sync   (default) add newly discovered kernels, drop removed ones, and
#            regenerate both artefacts.  Prints what changed.
#   --check  read-only.  Exit 1 when a kernel was added/removed upstream (or
#            when the generated artefacts are stale), with a concise diff.
#            This is what CI runs.
#   --json   print the discovered inventory as JSON without writing anything.
#   --verify additionally print every known-but-unbound kernel (curation
#            guidance) when used with --sync.
#
# Paths are derived from the script location, so the script works from any
# working directory.  Override them with --root / --millstone / --tilly (used
# by tests).
#
# Only Perl core modules are used (JSON::PP ships with Perl >= 5.14).

use strict;
use warnings;

use Cwd qw(abs_path);
use File::Basename qw(basename dirname);
use File::Find qw(find);
use File::Spec;
use Getopt::Long qw(GetOptions);
use JSON::PP ();

my $VERSION = '1.0.0';
my $GENERATOR = "scripts/sync_kernels.pl $VERSION";

my ($opt_check, $opt_sync, $opt_json, $opt_verify, $opt_quiet, $opt_help,
    $opt_root, $opt_millstone, $opt_tilly);

GetOptions(
    'check'      => \$opt_check,
    'sync'       => \$opt_sync,
    'json'       => \$opt_json,
    'verify'     => \$opt_verify,
    'quiet'      => \$opt_quiet,
    'root=s'     => \$opt_root,
    'millstone=s'=> \$opt_millstone,
    'tilly=s'    => \$opt_tilly,
    'help|h'     => \$opt_help,
) or do { usage(1); };

if ($opt_help) { usage(0); }

# --json is a read-only reporting mode; --check is a read-only gate.
my $mode = $opt_json  ? 'json'
         : $opt_check ? 'check'
         : $opt_sync  ? 'sync'
         :              'sync';

sub usage {
    my ($code) = @_;
    my $fh = $code ? *STDERR : *STDOUT;
    print {$fh} <<"USAGE";
usage: $0 [MODE] [PATHS]

Modes (default: --sync)
  --sync    regenerate the Tilly kernel inventory, adding new kernels
  --check   verify the inventory is current; exit 1 if it is stale
  --json    print the discovered inventory as JSON (read-only)
  --verify  with --sync, also print the unbound kernel list
  --quiet   suppress the per-kernel progress lines
  --help    show this help

Paths
  --root DIR        repository root
  --millstone DIR   millstone/kernels directory
  --tilly DIR       commissary/tilly directory
USAGE
    exit($code);
}

# ---------------------------------------------------------------------------
# Paths
# ---------------------------------------------------------------------------
my $script  = abs_path(__FILE__);
my $tilly   = $opt_tilly || ($opt_root ? File::Spec->catdir($opt_root, 'commissary', 'tilly')
                                      : dirname(dirname($script)));
my $root    = $opt_root || dirname(dirname($tilly));
my $millstone = $opt_millstone || File::Spec->catdir($root, 'millstone', 'kernels');

my $registry_path  = File::Spec->catfile($tilly, 'kernels', 'registry.json');
my $inventory_path = File::Spec->catfile($tilly, 'src', 'kernel_inventory.h');
my $bind_path      = File::Spec->catfile($tilly, 'src', 'kernel_bind.c');
my $manifest_path  = File::Spec->catfile($tilly, 'src', 'kernel_manifest.c');
my $curation_path  = File::Spec->catfile($tilly, 'kernels', 'CURATION.md');

# ---------------------------------------------------------------------------
# Discovery
# ---------------------------------------------------------------------------

sub read_text {
    my ($path) = @_;
    open my $fh, '<', $path or die "$path: $!\n";
    local $/;
    my $text = <$fh>;
    close $fh;
    return defined($text) ? $text : '';
}

# Collect the MULIB_IMPL_* switch(es) that turn a header into an
# implementation.  Prefer real preprocessor guards, then fall back to any
# MULIB_IMPL_* token (some headers document the switch in prose).
sub impl_switches {
    my ($text) = @_;
    my %seen;
    my @switches = grep { !$seen{$_}++ }
                   ($text =~ /#\s*if\s+defined\s*\(\s*(MULIB_IMPL_[A-Z0-9_]+)\s*\)/g);
    if (!@switches) {
        %seen = ();
        @switches = grep { !$seen{$_}++ }
                    ($text =~ /#\s*ifdef\s+(MULIB_IMPL_[A-Z0-9_]+)/g);
    }
    if (!@switches) {
        %seen = ();
        @switches = grep { !$seen{$_}++ }
                    ($text =~ /\b(MULIB_IMPL_[A-Z0-9_]+)\b/g);
    }
    return [ @switches[0 .. ($#switches > 7 ? 7 : $#switches)] ] if @switches;
    return [];
}

# Collect exported mulib_* function names.  A token is considered a function
# when it is followed by '('; this captures prototypes, static-inline
# definitions and calls alike, which is enough for an inventory.
sub exported_functions {
    my ($text) = @_;
    my %found;
    while ($text =~ /\b(mulib_[a-z0-9_]+)\s*\(/g) {
        $found{$1} = 1;
    }
    delete $found{$_} for grep { /(?:_H|_IMPL|_IMPLEMENTED)$/ } keys %found;
    return [ sort keys %found ];
}

sub discover {
    my ($dir) = @_;
    die "millstone/kernels not found: $dir\n" unless -d $dir;
    my @files;
    find(
        {
            wanted => sub {
                return unless -f $_;
                my $base = basename($_);
                return unless $base =~ /^mulib-[A-Za-z0-9_.+-]+\.h$/;
                push @files, $File::Find::name;
            },
            no_chdir => 1,
        },
        $dir
    );

    my @kernels;
    for my $path (sort @files) {
        my $rel = File::Spec->abs2rel($path, $dir);
        $rel =~ s{\\}{/}g;
        my $base = basename($path);
        my ($stem) = $base =~ /^mulib-(.*)\.h$/;
        next unless defined $stem;
        my $text = read_text($path);
        my $name = $stem;
        $name =~ s/[^A-Za-z0-9_]/_/g;
        my $symbol_stem = $stem;
        $symbol_stem =~ s/[^A-Za-z0-9_.]/-/g;
        $symbol_stem =~ s/-/./g;
        my $symbol = 'kernel.' . $symbol_stem;
        push @kernels, {
            name      => $name,
            header    => $rel,
            symbol    => $symbol,
            impl      => impl_switches($text),
            functions => exported_functions($text),
        };
    }
    return \@kernels;
}

# Headers already compiled into the shim are "bound".  Read them from
# kernel_bind.c (and kernel_manifest.c for cross-checking).
sub bound_headers {
    my ($path) = @_;
    return {} unless -f $path;
    my $text = read_text($path);
    my %set;
    $set{$1} = 1 while $text =~ /^\s*#\s*include\s+"(mulib-[^"]+\.h)"/mg;
    return \%set;
}

# ---------------------------------------------------------------------------
# Build the registry and the generated C header
# ---------------------------------------------------------------------------

sub build_registry {
    my ($kernels, $bound) = @_;
    my @entries;
    my $bound_count = 0;
    for my $kernel (@$kernels) {
        my $state = exists $bound->{$kernel->{header}} ? 'bound' : 'available';
        $bound_count++ if $state eq 'bound';
        push @entries, {
            name           => $kernel->{name},
            header         => $kernel->{header},
            symbol         => $kernel->{symbol},
            impl           => $kernel->{impl},
            functions      => $kernel->{functions},
            function_count => scalar @{ $kernel->{functions} },
            state          => $state,
        };
    }
    return {
        schema       => 1,
        generator    => $GENERATOR,
        source       => 'millstone/kernels',
        kernel_count => scalar @entries,
        bound_count  => $bound_count,
        kernels      => \@entries,
    };
}

sub c_string {
    my ($value) = @_;
    $value = '' unless defined $value;
    $value =~ s/\\/\\\\/g;
    $value =~ s/"/\\"/g;
    $value =~ s/\n/\\n/g;
    $value =~ s/\r/\\r/g;
    $value =~ s/\t/\\t/g;
    return '"' . $value . '"';
}

sub render_inventory {
    my ($registry) = @_;
    my $out = <<'HEADER';
/* Generated by scripts/sync_kernels.pl from millstone/kernels.
 * DO NOT EDIT.  Run `perl scripts/sync_kernels.pl --sync` instead. */
#ifndef TILLY_KERNEL_INVENTORY_H
#define TILLY_KERNEL_INVENTORY_H

#include <stddef.h>
#include "tilly/TillyKernel.h"

/* Every kernel header known to Tilly, bound or merely available.  The shim
 * exports this table through tilly_kernel_inventory_v1() so `tilly kernels
 * --inventory` can show what upstream provides. */
static const tilly_kernel_inventory_entry_t tilly_kernel_inventory[] = {
HEADER
    for my $entry (@{ $registry->{kernels} }) {
        my $impl = @{ $entry->{impl} } ? $entry->{impl}[0] : '';
        $out .= '    {'
              . '{' . c_string($entry->{name}) . ', ' . length($entry->{name}) . '}, '
              . '{' . c_string($entry->{header}) . ', ' . length($entry->{header}) . '}, '
              . '{' . c_string($impl) . ', ' . length($impl) . '}, '
              . '{' . c_string($entry->{symbol}) . ', ' . length($entry->{symbol}) . '}, '
              . $entry->{function_count} . "},\n";
    }
    $out .= <<'FOOTER';
};

#define TILLY_KERNEL_INVENTORY_COUNT \
    (sizeof(tilly_kernel_inventory) / sizeof(tilly_kernel_inventory[0]))

#endif /* TILLY_KERNEL_INVENTORY_H */
FOOTER
    return $out;
}

sub render_curation {
    my ($registry) = @_;
    my $out = <<'HEADER';
<!-- Generated by scripts/sync_kernels.pl. DO NOT EDIT. -->

# Tilly kernel curation

`registry.json` lists every kernel header found under `millstone/kernels`.
`state: bound` means the header is compiled into the loadable shim
(`src/kernel_bind.c` and `src/kernel_manifest.c`); `state: available` means
Tilly knows about the kernel but does not bind it yet.

Adding an available kernel to the shim is a manual, reviewed step: the header
must compile both with the host C compiler and with Cephyr's
`--emit-interface=sexp` (Cephyr's host x86-64 backend rejects the by-value
aggregate ABI used by some kernel headers).  For each candidate, add its
`#define <impl>` and `#include "<header>"` to both translation units, then add
`TILLY_KERNEL_SYMBOL(...)` rows in `kernel_bind.c` and rebuild.

HEADER
    $out .= sprintf("Discovered kernels: %d (bound: %d, available: %d).\n\n",
                    $registry->{kernel_count}, $registry->{bound_count},
                    $registry->{kernel_count} - $registry->{bound_count});
    my @bound = grep { $_->{state} eq 'bound' } @{ $registry->{kernels} };
    if (@bound) {
        $out .= "## Bound kernels\n\n";
        for my $entry (@bound) {
            my $impl = @{ $entry->{impl} } ? join(', ', @{ $entry->{impl} }) : '(header-only)';
            $out .= "- `$entry->{header}` -> `$entry->{symbol}` (`$impl`)\n";
        }
        $out .= "\n";
    }
    return $out;
}

sub write_atomic {
    my ($path, $content) = @_;
    my $dir = dirname($path);
    die "directory missing: $dir\n" unless -d $dir;
    my $tmp = "$path.tmp";
    open my $fh, '>', $tmp or die "$tmp: $!\n";
    print {$fh} $content;
    close $fh or die "$tmp: $!\n";
    rename $tmp, $path or die "rename $tmp -> $path: $!\n";
}

# ---------------------------------------------------------------------------
# Compare / validate
# ---------------------------------------------------------------------------

sub header_set {
    my ($registry) = @_;
    my $kernels = ($registry && $registry->{kernels}) || [];
    return { map { $_->{header} => $_ } @$kernels };
}

sub validate_bound {
    my ($registry, $bound) = @_;
    my $set = header_set($registry);
    my @problems;
    for my $header (sort keys %$bound) {
        if (!exists $set->{$header}) {
            push @problems, "bound kernel header is missing upstream: $header";
        }
    }
    return \@problems;
}

sub check_mode {
    my ($registry, $expected_inventory, $expected_curation, $bound) = @_;
    my @problems;

    my $existing_text = -f $registry_path ? read_text($registry_path) : '';
    my $existing;
    if (length $existing_text) {
        eval { $existing = JSON::PP->new->decode($existing_text); 1 }
            or push @problems, "registry.json is not valid JSON";
    }

    my $canonical = JSON::PP->new->canonical->pretty->encode($registry);
    $canonical =~ s/\n+\z/\n/;
    if (!defined $existing) {
        push @problems, 'registry.json is missing';
    } else {
        my $existing_canonical = JSON::PP->new->canonical->pretty->encode($existing);
        $existing_canonical =~ s/\n+\z/\n/;
        if ($existing_canonical ne $canonical) {
            my $old = header_set($existing);
            my $new = header_set($registry);
            my @added   = sort grep { !exists $old->{$_} } keys %$new;
            my @removed = sort grep { !exists $new->{$_} } keys %$old;
            push @problems, sprintf('%d new kernel(s) not added to Tilly: %s',
                                    scalar @added, join(', ', @added[0 .. ($#added > 9 ? 9 : $#added)]))
                if @added;
            push @problems, sprintf('%d kernel(s) removed upstream: %s',
                                    scalar @removed, join(', ', @removed[0 .. ($#removed > 9 ? 9 : $#removed)]))
                if @removed;
            push @problems, 'registry.json differs from the discovered inventory'
                unless @added || @removed;
        }
    }

    if (!-f $inventory_path || read_text($inventory_path) ne $expected_inventory) {
        push @problems, 'src/kernel_inventory.h is stale or missing';
    }
    if (!-f $curation_path || read_text($curation_path) ne $expected_curation) {
        push @problems, 'kernels/CURATION.md is stale or missing';
    }
    push @problems, @{ validate_bound($registry, $bound) };

    if (@problems) {
        print STDERR "sync_kernels: inventory is OUT OF DATE\n";
        print STDERR "  - $_\n" for @problems;
        print STDERR "  Run: perl scripts/sync_kernels.pl --sync\n";
        return 1;
    }
    print "sync_kernels: inventory is current ($registry->{kernel_count} kernels, "
        . "$registry->{bound_count} bound)\n" unless $opt_quiet;
    return 0;
}

# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

my $kernels = discover($millstone);
my $bound   = { %{ bound_headers($bind_path) }, %{ bound_headers($manifest_path) } };
my $registry = build_registry($kernels, $bound);
my $inventory = render_inventory($registry);

# "new" = discovered headers that the previous registry did not know about.
my $previous = {};
if (-f $registry_path) {
    eval { $previous = JSON::PP->new->decode(read_text($registry_path)); 1 } or $previous = {};
}
my $previous_set = header_set($previous);
my @new = grep { !exists $previous_set->{$_->{header}} } @{ $registry->{kernels} };
my $curation = render_curation($registry);

if ($mode eq 'json') {
    print JSON::PP->new->canonical->pretty->encode($registry);
    exit 0;
}

if ($mode eq 'check') {
    exit check_mode($registry, $inventory, $curation, $bound);
}

# --sync: never commit an inventory whose bound kernels vanished upstream.
my $bound_problems = validate_bound($registry, $bound);
if (@$bound_problems) {
    print STDERR "sync_kernels: refusing to sync\n";
    print STDERR "  - $_\n" for @$bound_problems;
    exit 1;
}

my $registry_json = JSON::PP->new->canonical->pretty->encode($registry);
$registry_json =~ s/\n+\z/\n/;
write_atomic($registry_path, $registry_json);
write_atomic($inventory_path, $inventory);
write_atomic($curation_path,  $curation);

if ($opt_verify) {
    my @available = grep { $_->{state} ne 'bound' } @{ $registry->{kernels} };
    printf "sync_kernels: %d available (unbound) kernel(s):\n", scalar @available;
    for my $entry (@available) {
        my $impl = @{ $entry->{impl} } ? $entry->{impl}[0] : '(header-only)';
        printf "  %-40s %-28s %s\n", $entry->{header}, $entry->{symbol}, $impl;
    }
}

unless ($opt_quiet) {
    printf "sync_kernels: %d kernels (%d bound, %d available), %d added\n",
        $registry->{kernel_count}, $registry->{bound_count},
        $registry->{kernel_count} - $registry->{bound_count}, scalar @new;
    if (@new) {
        print "  new kernel(s) added to Tilly:\n";
        print "    - $_->{header} -> $_->{symbol} ($_->{state})\n" for @new;
        print "  review kernels/CURATION.md before binding them into the shim\n";
    }
}
exit 0;
