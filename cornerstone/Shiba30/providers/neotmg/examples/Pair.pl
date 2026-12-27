use strict;
use warnings;
sub {
    my ($sdk)=@_;
    $sdk->register(action=>word_node=>sub {
        my ($ctx)=@_;
        my $begin=$ctx->{pos};
        my $source=substr($ctx->{input},$begin);
        return undef unless $source =~ /\A([a-z]+)/;
        my $word=$1;
        my $end=$begin+length($word);
        return {consume=>length($word),text=>"N\tword\t$begin\t$end\t".unpack("H*",$word)."\t-\n"};
    });
    $sdk->register(action=>root_node=>sub {
        my ($ctx)=@_;
        return {consume=>0,text=>"N\tpair\t0\t$ctx->{pos}\t-\t0,1\nR\t2\n"};
    });
};
