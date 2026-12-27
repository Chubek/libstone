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
    my $f={name=>$n,type=>$t};
    if (eat('=')) {
        die "expected field id at token ".($i+1)."\n" unless at() =~ /^[0-9]+$/;
        $f->{id}=$tok->[$i++];
    }
    return $f;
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
# Validate all external model shapes before dereferencing them. Metadata outside
# the core fields is allowed for third-party frontends.
my %primitive=map {$_=>1} qw(i32 i64 u32 u64 bool f32 f64 string bytes);
sub scalar_value { defined($_[0]) && !ref($_[0]) }
sub identifier { scalar_value($_[0]) && $_[0] =~ /\A$id\z/ }
sub natural { scalar_value($_[0]) && $_[0] =~ /\A[0-9]+\z/ }
sub primitive_types { return sort keys %primitive }
sub is_primitive { return !!$primitive{$_[0]} }
sub unique {
    my ($seen,$n)=@_;
    die "invalid identifier\n" unless identifier($n);
    die "duplicate name $n\n" if $seen->{$n}++;
}
sub field_ids {
    my ($fields)=@_;
    die "invalid field list\n" unless ref($fields) eq 'ARRAY';
    my (%seen,@ids);
    # Assign all explicit numbers first. Legacy fields get the first unused
    # positive number, in declaration order. Explicit numbers survive reorder.
    for my $i (0..$#$fields) {
        my $f=$fields->[$i];
        die "invalid field\n" unless ref($f) eq 'HASH';
        next unless exists $f->{id};
        my $raw=$f->{id};
        die "invalid field id\n" unless natural($raw);
        my $number=Math::BigInt->new($raw);
        die "field id outside 1..536870911 or reserved range 19000..19999\n"
            if $number<1 || $number>536870911 || $number>=19000 && $number<=19999;
        my $n=0+$number->bstr;
        die "duplicate field id $n\n" if $seen{$n}++;
        $ids[$i]=$n;
    }
    my $next=1;
    for my $i (0..$#$fields) {
        next if defined $ids[$i];
        while ($seen{$next} || $next>=19000 && $next<=19999) { ++$next }
        die "no field ids available\n" if $next>536870911;
        $ids[$i]=$next;
        $seen{$next++}=1;
    }
    return \@ids;
}
sub validate {
    my ($m)=@_;
    die "invalid model\n" unless ref($m) eq 'HASH' && ref($m->{records}) eq 'ARRAY' && ref($m->{methods}) eq 'ARRAY';
    my %types=%primitive;
    my %names;
    unique(\%names,$m->{name});
    for my $r (@{$m->{records}}) {
        die "invalid record shape\n" unless ref($r) eq 'HASH'
            && ref($r->{fields}) eq 'ARRAY' && !exists $r->{args} && !exists $r->{code};
        unique(\%types,$r->{name}); unique(\%names,$r->{name});
    }
    for my $f (@{$m->{methods}}) {
        die "invalid method shape\n" unless ref($f) eq 'HASH'
            && ref($f->{args}) eq 'ARRAY' && !exists $f->{fields};
        unique(\%names,$f->{name});
        die "unknown result type ".(scalar_value($f->{type})?$f->{type}:'(invalid)')."\n"
            unless identifier($f->{type}) && $types{$f->{type}};
    }
    for my $d (@{$m->{records}},@{$m->{methods}}) {
        my %local;
        my $fields=$d->{fields}//$d->{args};
        for my $f (@$fields) {
            die "invalid field shape\n" unless ref($f) eq 'HASH';
            unique(\%local,$f->{name});
            die "unknown type ".(scalar_value($f->{type})?$f->{type}:'(invalid)')."\n"
                unless identifier($f->{type}) && $types{$f->{type}};
        }
        field_ids($fields);
        next unless exists $d->{code};
        die "executable methods require integer arguments and result\n"
            if grep { $_->{type}!~/^[iu](32|64)$/ } ($d,@$fields);
        my $code=$d->{code};
        die "missing return in $d->{name}\n" unless ref($code) eq 'ARRAY' && @$code;
        for my $ins (@$code) {
            die "invalid instruction\n" unless ref($ins) eq 'ARRAY' && @$ins;
            my ($op,@args)=@$ins;
            die "bad opcode\n" unless scalar_value($op);
            my $sig=$sig{$op}//die "bad opcode $op\n";
            die "bad arity for $op\n" unless @args==length $sig;
            for my $ch (split //,$sig) {
                my $a=shift @args;
                die "invalid operand\n" unless scalar_value($a) &&
                    ($ch eq 'l' ? natural($a) && Math::BigInt->new($a)<@$code :
                     identifier($a) || $ch eq 'v' && natural($a));
            }
        }
        die "missing return in $d->{name}\n" unless $code->[-1][0] eq 'return';
    }
    return $m;
}
# Only requirements evaluated before any body effect (a contiguous entry
# prefix) and referring to arguments/literals are safe interface predicates.
# Others remain runtime requirements in the executable model.
sub preconditions {
    my ($method)=@_;
    my %arg=map {$_->{name}=>1} @{$method->{args}};
    my @out;
    for my $ins (@{$method->{code}//[]}) {
        last unless $ins->[0] eq 'require';
        last unless $arg{$ins->[1]} || natural($ins->[1]);
        push @out,$ins->[1];
    }
    return \@out;
}
sub run {
    my ($m,$name,$values,$limit)=@_;
    validate($m);
    my ($f)=grep { $_->{name} eq $name } @{$m->{methods}};
    die "no implementation for $name\n" unless $f && $f->{code};
    die "wrong number of arguments\n" unless ref($values) eq 'ARRAY' && @$values==@{$f->{args}};
    die "invalid NeoIDL step limit\n" if defined($limit) && !natural($limit);
    my %r;
    for my $j (0..$#$values) {
        die "expected a natural number\n" unless natural($values->[$j]);
        $r{$f->{args}[$j]{name}}=Math::BigInt->new($values->[$j]);
    }
    my $value=sub {
        my ($x)=@_;
        return Math::BigInt->new($x) if natural($x);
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
sub read_model {
    my ($text)=@_;
    return validate(decode_json($text)) if $text =~ /\A\s*\{/;
    return decode($text);
}
sub decode {
    my ($text)=@_;
    my @models=$text=~/^[^\r\n]*?\@NeoIDL\/1 (\{[^\n]+\})\s*$/mg;
    die "expected one NeoIDL/1 payload\n" unless @models==1;
    return validate(decode_json($models[0]));
}
1;
