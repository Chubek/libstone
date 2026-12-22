package Example::LineIDL;
use strict;
use warnings;
# A tiny custom frontend. Each method takes no parameters.
sub {
    my ($sdk)=@_;
    $sdk->register(frontend=>lines=>sub {
        my ($text)=@_;
        my ($module,@lines)=split /\r?\n/,$text;
        my @methods;
        for my $line (@lines) {
            my ($n,$type)=$line=~/^(\w+)\s+(\w+)$/ or die "expected NAME TYPE\n";
            push @methods,{name=>$n,type=>$type,args=>[]};
        }
        return {name=>$module,records=>[],methods=>\@methods};
    });
};
