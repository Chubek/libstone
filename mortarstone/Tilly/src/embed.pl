#!/usr/bin/env perl
# embed.pl - embed one source file as a C++ string literal.
use strict;
use warnings;
if (@ARGV != 3) { die "usage: embed.pl SYMBOL INPUT OUTPUT\n"; }
my ($symbol, $input, $output) = @ARGV;
open my $in, '<', $input or die "$input: $!";
local $/;
my $text = <$in>;
close $in;
open my $out, '>', $output or die "$output: $!";
print {$out} "/* generated from $input; do not edit */\n";
print {$out} "extern const char $symbol" . "[] =\nR\"tilly(\n$text)tilly\";\n";
close $out;
