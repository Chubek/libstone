package NeoTMG::Native;

use strict;
use warnings;
use File::Spec ();
use XSLoader ();

our $VERSION = '1.00';
XSLoader::load(__PACKAGE__, $VERSION);

sub open {
    die "Usage: NeoTMG::Native::open(path)\n"
        unless @_ == 1 && defined $_[0] && length $_[0];
    return _open(File::Spec->rel2abs($_[0]));
}

1;
