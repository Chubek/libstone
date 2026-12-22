#!/usr/bin/env perl
use strict;
use warnings;
use FindBin;
use lib "$FindBin::Bin/../lib";
use NeoTMG;
my $sdk=NeoTMG->new;
$sdk->load("$FindBin::Bin/../examples/extensions/Tools.pl");
my $compiler=$sdk->compile(NeoTMG::read_file("$FindBin::Bin/../examples/postfix.t"));
for my $expr (@ARGV ? @ARGV : ('1+2*3','4-2-1')) {
    my $artifact=$compiler->run($expr,full=>1);
    $sdk->pipeline($artifact,['postfix-ir'],'listing');
}
