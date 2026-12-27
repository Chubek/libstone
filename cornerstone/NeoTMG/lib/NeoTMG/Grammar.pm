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
    my $original=$src;
    my $directive_location='1:1';
    my $directive_error=sub { die "grammar $directive_location: $_[0]\n" };
    my ($start,$skip);
    my $prefix='';
    my %tokens;
    while ($src=~s/\A\s*%([^\n]*)\n?//) {
        my $line=$1; my $padding=$&;
        $directive_location=TMG::loc($original,length($prefix)+index($padding,'%'));
        $padding=~s/[^\n]/ /g; $prefix.=$padding;
        if ($line=~/^start\s+(\w+)\s*$/) { $directive_error->('duplicate start directive') if defined $start; $start=$1; next }
        if ($line=~m{^skip\s+/(.*)/\s*$}) {
            my $pat=$1;
            $directive_error->('duplicate skip directive') if defined $skip;
            $skip=eval { qr/\G(?:$pat)/ };
            $directive_error->("invalid skip regex: $@") if $@;
            next;
        }
        if ($line=~m{^token\s+([a-zA-Z_]\w*)\s+/(.*)/\s*$}) {
            my ($n,$pat)=($1,$2);
            $directive_error->("token conflicts with built-in action $n") if TMG::builtin($n);
            $directive_error->("duplicate token $n") if exists $actions{$n} || exists $tokens{$n};
            my $re=eval { qr/\G(?:$pat)/ };
            $directive_error->("invalid token regex $n: $@") if $@;
            $tokens{$n}=$re;
            my $empty=''; pos($empty)=0;
            $directive_error->("empty token $n") if $empty=~/$re/gc && pos($empty)==0;
            next;
        }
        $directive_error->("unknown grammar directive %$line");
    }
    my $parser=TMG->new($prefix.$src,start=>$start,actions=>\%actions,tokens=>\%tokens,strict_grammar=>$opt{strict_grammar});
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
sub analysis {
    my ($self)=@_;
    die "alternate parser does not expose TMG analysis\n" unless $self->{parser};
    return $self->{parser}->analysis;
}
sub ir {
    my ($self)=@_;
    die "alternate parser does not expose TMG IR\n" unless $self->{parser};
    return $self->{parser}->ir;
}
sub verify_ir {
    my ($self,@args)=@_;
    die "alternate parser does not expose TMG IR\n" unless $self->{parser};
    return $self->{parser}->verify_ir(@args);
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
