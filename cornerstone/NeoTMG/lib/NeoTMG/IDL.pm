package NeoTMG::IDL;
use strict;
use warnings;
use Math::BigInt;
use JSON::PP;
use NeoTMG;
our ($tok,$i);
my $id=qr/[A-Za-z_][A-Za-z0-9_]*/;
sub at { $tok->[$i]//'' }
sub eat { return 0 unless at() eq $_[0]; ++$i; return 1 }
sub need { die "token ".($i+1).": expected $_[0], found '".at()."'\n" unless eat($_[0]) }
sub name { die "expected identifier at token ".($i+1)."\n" unless at() =~ /^$id$/; return $tok->[$i++] }
sub field {
    my $n=name(); need(':'); my $t=name();
    return {name=>$n,type=>$t};
}
sub operand { return at() =~ /^\d+$/ ? $tok->[$i++] : name() }
my %sig=(inc=>'r',dec=>'rl',goto=>'l',set=>'rv',return=>'v',require=>'v',add=>'rv',mul=>'rv');
sub body {
    my (@code,%labels);
    until (eat('}')) {
        my $op=name();
        if (eat(':')) {
            die "duplicate label $op\n" if exists $labels{$op};
            $labels{$op}=scalar @code; next;
        }
        my $types=$sig{$op} or die "unknown instruction $op\n";
        my @ins=($op);
        for my $type (split //,$types) {
            need(',') if @ins>1;
            push @ins,$type eq 'v' ? operand() : name();
        }
        need(';'); push @code,\@ins;
    }
    for my $ins (@code) {
        next unless $ins->[0] eq 'goto' || $ins->[0] eq 'dec';
        $ins->[-1]=$labels{$ins->[-1]}//die "unknown label $ins->[-1]\n";
    }
    return \@code;
}
sub parse {
    my ($sdk,$scanner,$src)=@_;
    $src=~s/\r\n?/\n/g;
    $src=~s{//[^\n]*}{}g;
    my $lines=$sdk->translate($scanner,$src,full=>1)->{data};
    local $tok=[split /\n/,$lines];
    local $i=0;
    need('module');
    my $m={name=>name(),records=>[],methods=>[]};
    need(';');
    while (length at()) {
        if (eat('record')) {
            my $r={name=>name(),fields=>[]}; need('{');
            until (eat('}')) { push @{$r->{fields}},field(); need(';') }
            eat(';'); push @{$m->{records}},$r;
        } else {
            need('fn'); my $f={name=>name(),args=>[]}; need('(');
            unless (eat(')')) {
                do { push @{$f->{args}},field() } while eat(',');
                need(')');
            }
            need(':'); $f->{type}=name();
            unless (eat(';')) { need('{'); $f->{code}=body() }
            push @{$m->{methods}},$f;
        }
    }
    return $m;
}
sub unique {
    my ($seen,$n)=@_;
    die "invalid identifier\n" unless defined $n && $n =~ /^$id\z/;
    die "duplicate name $n\n" if $seen->{$n}++;
}
sub validate {
    my ($m)=@_;
    die "invalid model\n" unless ref($m) eq 'HASH' && ref($m->{records}) eq 'ARRAY' && ref($m->{methods}) eq 'ARRAY';
    my %types=map {$_=>1} qw(i32 i64 u32 u64 bool f32 f64 string bytes);
    my %names;
    unique(\%names,$m->{name});
    for my $r (@{$m->{records}}) {
        unique(\%types,$r->{name}); unique(\%names,$r->{name});
    }
    for my $d (@{$m->{records}},@{$m->{methods}}) {
        my %local;
        my $fields=$d->{fields}//$d->{args};
        die "missing fields or arguments\n" unless ref($fields) eq 'ARRAY';
        if (exists $d->{args}) {
            unique(\%names,$d->{name});
            die "unknown result type $d->{type}\n" unless $types{$d->{type}};
        }
        for my $f (@$fields) {
            unique(\%local,$f->{name});
            die "unknown type $f->{type}\n" unless $types{$f->{type}};
        }
        next unless exists $d->{code};
        die "executable methods require integer arguments and result\n"
            if grep { $_->{type}!~/^[iu](32|64)$/ } ($d,@$fields);
        my $code=$d->{code};
        die "missing return in $d->{name}\n" unless ref($code) eq 'ARRAY' && @$code && $code->[-1][0] eq 'return';
        for my $ins (@$code) {
            my ($op,@args)=@$ins;
            my $sig=$sig{$op}//die "bad opcode $op\n";
            die "bad arity for $op\n" unless @args==length $sig;
            for my $ch (split //,$sig) {
                my $a=shift @args;
                die "invalid operand\n" unless defined($a) && !ref($a) &&
                    ($ch eq 'l' ? $a=~/^\d+$/ && $a<@$code :
                     $a=~/^$id$/ || $ch eq 'v' && $a=~/^\d+$/);
            }
        }
    }
    return $m;
}
sub run {
    my ($m,$name,$values,$limit)=@_;
    validate($m);
    my ($f)=grep { $_->{name} eq $name } @{$m->{methods}};
    die "no implementation for $name\n" unless $f && $f->{code};
    die "wrong number of arguments\n" unless @$values==@{$f->{args}};
    my %r;
    for my $j (0..$#$values) {
        die "expected a natural number\n" unless $values->[$j]=~/^\d+\z/;
        $r{$f->{args}[$j]{name}}=Math::BigInt->new($values->[$j]);
    }
    my $value=sub {
        my ($x)=@_;
        return Math::BigInt->new($x) if $x=~/^\d+$/;
        return $r{$x}//=Math::BigInt->bzero();
    };
    my $pc=0;
    while (1) {
        die "NeoIDL step limit\n" if defined($limit) && --$limit<0;
        my ($op,$x,$y)=@{$f->{code}[$pc++]};
        if ($op eq 'goto') { $pc=$x; next }
        my $v=$value->($x);
        if ($op eq 'return') { return $v->bstr }
        elsif ($op eq 'inc') { $v->binc }
        elsif ($op eq 'dec') { if ($v->is_zero) { $pc=$y } else { $v->bdec } }
        elsif ($op eq 'set') { $r{$x}=$value->($y)->copy }
        elsif ($op eq 'add') { $v->badd($value->($y)) }
        elsif ($op eq 'mul') { $v->bmul($value->($y)) }
        elsif ($op eq 'require') { die "contract rejected $name\n" if $v->is_zero }
    }
}
sub encode {
    my ($model,$text,$marker)=@_;
    $text.="\n" unless $text=~/\n\z/;
    return $text.$marker.'@NeoIDL/1 '.JSON::PP->new->canonical->ascii->encode($model)."\n";
}
sub decode {
    my ($text)=@_;
    my @models=$text=~/^[^\r\n]*?\@NeoIDL\/1 (\{[^\n]+\})\s*$/mg;
    die "expected one NeoIDL/1 payload\n" unless @models==1;
    return validate(decode_json($models[0]));
}
1;
