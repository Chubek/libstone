use strict;
use warnings;
use FindBin;
use lib "$FindBin::Bin/../../lib";
use JSON::PP;
use Test::More;
require "$FindBin::Bin/KrnIDL.pl";

my $json = JSON::PP->new->canonical;
my $int = {spelling => 'int', pointers => 0, has_extent => JSON::PP::false,
           unsigned => JSON::PP::false};
my $float = {spelling => 'float', pointers => 0, has_extent => JSON::PP::false,
             unsigned => JSON::PP::false};
my $bad = {%$int, unsigned => JSON::PP::true};
sub fn {
    my ($name, $type) = @_;
    return {name => $name, symbol => $name, definition => JSON::PP::true,
            variadic => JSON::PP::false, parameters => [], return_type => $type,
            call_abi => 'c-default'};
}
my $input = {format => 'KrnIDL-input/1', kernel => 'test',
             target => {int_bits => 32, long_bits => 64, long_long_bits => 64},
             types => [], functions => [fn('integer',$int), fn('floating',$float),
                                        fn('contradictory',$bad)]};
my $output = $json->decode(NeoTMG::KrnIDL::generate($json->encode($input)));
is_deeply([map {$_->{name}} @{$output->{portable}{methods}}], ['integer'],
          'only evidenced portable type is emitted');
is_deeply([map {$_->{name}} @{$output->{portable_excluded}}],
          ['floating', 'contradictory'], 'unknown float format and conflicting integer excluded');
is($output->{portable}{methods}[0]{type}, 'i32', 'integer wire type');
done_testing;
