package NeoTMG::Grammar;
use strict;
use warnings;
use TMG;

# Declarations occupy the beginning of a grammar. After the first ordinary
# line, all input is passed to the historical TMG parser verbatim.
sub compile {
    my ($class,$sdk,$src,%opt)=@_;
    if (defined $opt{parser}) {
        my $name=$opt{parser};
        my $parse=$sdk->{parser}{$name} or die "unknown parser $name\n";
        return bless {parse=>$parse,source=>$src,name=>$name},$class;
    }
    my %actions=%{$sdk->{action}//{}};
    my ($start,$skip);
    my %tokens;
    while ($src=~s/\A\s*%([^\n]*)\n?//) {
        my $line=$1;
        if ($line=~/^start\s+(\w+)\s*$/) { $start=$1; next }
        if ($line=~m{^skip\s+/(.*)/\s*$}) {
            my $pat=$1;
            $skip=qr/\G(?:$pat)/;
            next;
        }
        if ($line=~m{^token\s+([a-zA-Z_]\w*)\s+/(.*)/\s*$}) {
            my ($n,$pat)=($1,$2);
            die "duplicate token $n\n" if exists $actions{$n} || exists $tokens{$n};
            $tokens{$n}=qr/\G(?:$pat)/;
            next;
        }
        die "unknown grammar directive %$line\n";
    }
    my $parser=TMG->new($src);
    for my $n (keys %tokens) {
        die "token conflicts with rule $n\n" if exists $parser->{rules}{$n};
        my $re=$tokens{$n};
        $actions{$n}=sub {
            my ($ctx)=@_;
            my $str=$ctx->{input};
            pos($str)=$ctx->{pos};
            $str=~/$skip/gc if $skip;
            my $begin=pos($str);
            return undef unless $str=~/$re/gc;
            die "empty token $n\n" if pos($str)==$begin;
            my $lexeme=substr($str,$begin,pos($str)-$begin);
            return {consume=>pos($str)-$ctx->{pos},word=>$lexeme,text=>$lexeme};
        };
    }
    return bless {parser=>$parser,actions=>\%actions,start=>$start},$class;
}
sub run {
    my ($self,$input,%opt)=@_;
    if (my $parse=$self->{parse}) {
        my $artifact=$parse->($self->{source},$input,\%opt);
        die "$self->{name} returned an invalid parser artifact\n"
            unless ref($artifact) eq 'HASH' && defined $artifact->{kind} && defined $artifact->{data};
        return {diagnostic=>'',%$artifact};
    }
    $opt{start}//=$self->{start};
    my $r=$self->{parser}->run($input,%opt,actions=>$self->{actions});
    die $r->{diagnostic}.$r->{error}."\n" unless $r->{ok};
    return {data=>$r->{output},kind=>'text',diagnostic=>$r->{diagnostic}};
}
1;
