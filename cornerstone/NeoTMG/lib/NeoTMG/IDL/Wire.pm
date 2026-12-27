package NeoTMG::IDL::Wire;
use strict;
use warnings;
use NeoTMG::IDL ();
use Math::BigInt;
use JSON::PP ();
use POSIX qw(isfinite);
use Scalar::Util qw(looks_like_number refaddr);

# A typed JSON-compatible boundary, not a protobuf/CBOR binary codec.
# Integer values are canonical decimal strings (including i64 and u64), so
# intermediaries with IEEE double numbers cannot truncate them.
my %ranges=(
    i32=>['-2147483648','2147483647'], u32=>['0','4294967295'],
    i64=>['-9223372036854775808','9223372036854775807'],
    u64=>['0','18446744073709551615'],
);
sub _fail { die "wire $_[0]: $_[1]\n" }
sub _integer {
    my ($v,$type,$path)=@_;
    _fail($path,"expected decimal integer for $type") unless defined($v)
        && !ref($v) && $v=~/\A-?[0-9]+\z/;
    my $n=Math::BigInt->new($v);
    my ($min,$max)=@{$ranges{$type}};
    _fail($path,"$type range exceeded") if $n<$min || $n>$max;
    return ''.$n->bstr;
}
sub _canonical {
    my ($records,$type,$v,$path,$depth,$active,$left)=@_;
    _fail($path,"nesting limit") if $depth>128;
    _fail($path,"value count limit") if --$$left<0;
    return _integer($v,$type,$path) if exists $ranges{$type};
    if ($type eq 'bool') {
        _fail($path,"expected JSON boolean") unless JSON::PP::is_bool($v);
        return $v ? JSON::PP::true : JSON::PP::false;
    }
    if ($type eq 'f32' || $type eq 'f64') {
        _fail($path,"expected finite $type") unless defined($v) && !ref($v)
            && looks_like_number($v) && isfinite(0+$v);
        my $n=0+$v;
        $n=unpack('f>',pack('f>',$n)) if $type eq 'f32';
        _fail($path,"$type range exceeded") unless isfinite($n);
        return $n;
    }
    if ($type eq 'string') {
        _fail($path,"expected Unicode string") unless defined($v) && !ref($v)
            && utf8::valid($v) && $v!~/[\x{D800}-\x{DFFF}\x{110000}-\x{7FFFFFFF}]/;
        return "$v";
    }
    if ($type eq 'bytes') {
        _fail($path,"expected byte array") unless ref($v) eq 'ARRAY';
        _fail($path,"value count limit") if @$v>$$left;
        $$left-=@$v;
        my @bytes;
        for my $i (0..$#$v) {
            my $b=$v->[$i];
            _fail("$path\[$i\]","expected byte from 0 to 255")
                unless NeoTMG::IDL::natural($b) && length($b)<=3 && $b<=255;
            push @bytes,0+$b;
        }
        return \@bytes;
    }
    my $r=$records->{$type} or _fail($path,"unknown record type $type");
    _fail($path,"expected $type object") unless ref($v) eq 'HASH';
    my $address=refaddr($v);
    _fail($path,"cyclic host value") if $active->{$address};
    local $active->{$address}=1;
    my %defined=map {$_->{name}=>1} @{$r->{fields}};
    for my $k (sort keys %$v) {
        _fail("$path.$k","unknown record member") unless $defined{$k};
    }
    my %out;
    for my $f (@{$r->{fields}}) {
        my $n=$f->{name};
        _fail("$path.$n","missing required record member") unless exists $v->{$n};
        $out{$n}=_canonical($records,$f->{type},$v->{$n},"$path.$n",$depth+1,$active,$left);
    }
    return \%out;
}
sub _records { return {map {$_->{name}=>$_} @{$_[0]{records}}} }
sub _method {
    my ($m,$name)=@_;
    my ($f)=grep {$_->{name} eq $name} @{$m->{methods}};
    die "unknown wire method $name\n" unless $f;
    return $f;
}
sub validate_value {
    my ($m,$type,$value)=@_;
    NeoTMG::IDL::validate($m);
    my $left=100000;
    return _canonical(_records($m),$type,$value,'value',0,{},\$left);
}
sub marshal_args {
    my ($m,$name,$values)=@_;
    NeoTMG::IDL::validate($m);
    my $f=_method($m,$name);
    my @input;
    if (ref($values) eq 'ARRAY') {
        die "wrong number of wire arguments\n" unless @$values==@{$f->{args}};
        @input=@$values;
    } elsif (ref($values) eq 'HASH') {
        my %names=map {$_->{name}=>1} @{$f->{args}};
        for my $k (keys %$values) { die "unknown wire argument $k\n" unless $names{$k} }
        for my $a (@{$f->{args}}) {
            die "missing wire argument $a->{name}\n" unless exists $values->{$a->{name}};
            push @input,$values->{$a->{name}};
        }
    } else { die "expected wire arguments array or object\n" }
    my $records=_records($m);
    my $left=100000;
    return [map { my $a=$f->{args}[$_];
        _canonical($records,$a->{type},$input[$_],"argument.$a->{name}",0,{},\$left)
    } 0..$#input];
}
sub marshal_result {
    my ($m,$name,$value)=@_;
    NeoTMG::IDL::validate($m);
    my $f=_method($m,$name);
    my $left=100000;
    return _canonical(_records($m),$f->{type},$value,'result',0,{},\$left);
}
sub invoke {
    my ($m,$name,$values,$limit)=@_;
    my $input=marshal_args($m,$name,$values);
    my $method=_method($m,$name);
    die "no implementation for $name\n" unless exists $method->{code};
    die "wire boundary: the natural-counter runtime cannot execute negative input\n"
        if grep {/\A-/} @$input;
    my $result=NeoTMG::IDL::run($m,$name,$input,$limit//1_000_000);
    return marshal_result($m,$name,$result);
}

# Conservative schema compatibility: old declarations and required fields
# remain, with the same names, types and effective field numbers. Unlike
# protobuf parsing compatibility, this also rejects new required members.
# Method/argument ordering changes with stable IDs are wire compatible but
# may affect positional SDK callers.
sub compatibility {
    my ($old,$new)=@_;
    NeoTMG::IDL::validate($old); NeoTMG::IDL::validate($new);
    my @issues;
    push @issues,"module renamed $old->{name} -> $new->{name}" if $old->{name} ne $new->{name};
    for my $kind (qw(records methods)) {
        my $member=$kind eq 'records' ? 'fields' : 'args';
        my %next=map {$_->{name}=>$_} @{$new->{$kind}};
        for my $a (@{$old->{$kind}}) {
            my $n=$a->{name};
            my $b=$next{$n};
            if (!$b) { push @issues,"removed $kind declaration $n"; next }
            push @issues,"$n result type changed" if $kind eq 'methods' && $a->{type} ne $b->{type};
            my $aid=NeoTMG::IDL::field_ids($a->{$member});
            my $bid=NeoTMG::IDL::field_ids($b->{$member});
            my %prior=map {$a->{$member}[$_]{name}=>[$a->{$member}[$_],$aid->[$_]]} 0..$#$aid;
            my %current=map {$b->{$member}[$_]{name}=>[$b->{$member}[$_],$bid->[$_]]} 0..$#$bid;
            for my $f (sort keys %prior) {
                if (!$current{$f}) { push @issues,"removed $n.$f"; next }
                push @issues,"$n.$f type changed" if $prior{$f}[0]{type} ne $current{$f}[0]{type};
                push @issues,"$n.$f field id changed" if $prior{$f}[1] != $current{$f}[1];
            }
            push @issues,map {"added required $n.$_"} sort grep {!exists $prior{$_}} keys %current;
        }
    }
    return \@issues;
}
1;
