package NeoTMG::GrammarDiagnostics;
use strict;
use warnings;
use NeoTMG::Diagnostics ();
sub {
    my ($sdk)=@_;
    NeoTMG::Diagnostics::install($sdk);
};
