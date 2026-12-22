use strict;
use warnings;
use Test::More;
use File::Temp qw(tempdir);
my $tool=$ENV{PROTOC}//'protoc';
plan skip_all=>'set PROTOC to run descriptor validation'
    unless -x $tool || grep {-x "$_/$tool"} split /:/,$ENV{PATH};
my $dir=tempdir(CLEANUP=>1);
is(system($^X,'bin/neotmg','idl','proto3','examples/math.neo','-o',"$dir/math.proto"),0,'generate proto3');
is(system($tool,"-I$dir","--descriptor_set_out=$dir/math.desc","$dir/math.proto"),0,'protoc accepts generated service');
ok(-s "$dir/math.desc",'descriptor present');
done_testing;
