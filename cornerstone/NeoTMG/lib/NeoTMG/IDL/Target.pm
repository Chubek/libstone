package NeoTMG::IDL::Target;
use strict;
use warnings;
use NeoTMG::IDL ();

# Target naming rules govern declarations; field/argument checks are kept
# separate because some languages allow keywords in member positions.
my %wit_reserved=map {$_=>1} qw(as async bool borrow char enum error-context
    export f32 f64 flags from func future import include interface list option
    own package record resource result s8 s16 s32 s64 static stream string
    tuple type u8 u16 u32 u64 use variant with world constructor);
my %ts_reserved=map {$_=>1} qw(any abstract arguments as assert asserts async
    await bigint boolean break case catch class const constructor continue
    debugger declare default delete do else enum eval export extends false
    finally for function get global if implements import in infer instanceof
    interface intrinsic is keyof let module namespace never new null number
    object of override package private protected public readonly require
    return satisfies set static string super switch symbol this throw true
    try type typeof undefined unique unknown var void while with yield
    Uint8Array);
my %webidl_reserved=map {$_=>1} qw(any attribute boolean byte callback const
    constructor deleter dictionary double enum false float FrozenArray
    getter implements includes inherit interface iterable legacycaller long
    maplike mixin namespace null object observablearray octet optional
    or partial Promise readonly record required sequence setlike setter short
    static stringifier symbol true typedef undefined unrestricted unsigned
    void DOMString ByteString USVString Uint8Array ArrayBuffer);
sub target_name {
    my ($spec,$n)=@_;
    if (($spec->{case}//'') eq 'kebab') {
        $n=~s/([a-z0-9])([A-Z])/$1-$2/g;
        $n=lc $n; $n=~s/_/-/g;
        die "invalid WIT name $n\n" unless $n=~/^[a-z][a-z0-9]*(?:-[a-z][a-z0-9]*)*$/;
        $n="%$n" if $wit_reserved{$n};
    }
    return $n;
}
sub target_type {
    my ($spec,$type)=@_;
    return $spec->{types}{$type} if exists $spec->{types}{$type};
    my $name=target_name($spec,$type);
    # Force message (rather than scalar) resolution even for records named
    # int32, uint64, etc. NeoIDL's current proto3 profile has no package.
    return $spec->{name} eq 'proto3' && !NeoTMG::IDL::is_primitive($type)
        ? ".$name" : $name;
}
sub validate {
    my ($spec,$m)=@_;
    NeoTMG::IDL::validate($m);
    my $target=$spec->{name};
    my $name=sub { target_name($spec,$_[0]) };
    my %declarations;
    my %records=map {$_->{name}=>$_} @{$m->{records}};
    my @declarations=($m->{name},map {$_->{name}} @{$m->{records}},@{$m->{methods}});
    for my $n (@declarations) {
        my $spelling=$name->($n);
        die "target name collision $spelling\n" if $declarations{$spelling}++;
    }
    if ($target eq 'typescript' || $target eq 'webidl') {
        my $reserved=$target eq 'typescript' ? \%ts_reserved : \%webidl_reserved;
        for my $n ($m->{name},map {$_->{name}} @{$m->{records}}) {
            die "reserved $target declaration name $n\n" if $reserved->{$n};
        }
    }
    if ($target eq 'proto3') {
        my %messages=map {$_=>1} ($m->{name},keys %records);
        for my $f (@{$m->{methods}}) {
            for my $suffix (qw(Request Response)) {
                my $n=$f->{name}.$suffix;
                die "generated message name collision $n\n" if $messages{$n}++;
            }
        }
    }
    # WIT values and WebIDL's required dictionary members have no finite
    # representation for direct/indirect by-value recursion. Proto3 and TS
    # can represent recursive schemas; their host values are checked separately.
    if ($target eq 'wit' || $target eq 'webidl' || $target eq 'contract') {
        my (%incoming,%parents);
        for my $r (@{$m->{records}}) {
            my $n=$r->{name};
            $incoming{$n}=0;
            for my $f (@{$r->{fields}}) {
                next unless exists $records{$f->{type}};
                ++$incoming{$n};
                push @{$parents{$f->{type}}},$n;
            }
        }
        my @ready=sort grep {!$incoming{$_}} keys %incoming;
        for (my $i=0;$i<@ready;++$i) {
            push @ready,grep {!--$incoming{$_}} @{$parents{$ready[$i]}//[]};
        }
        my @cycle=sort grep {$incoming{$_}} keys %incoming;
        die "$target cannot represent recursive required records: @cycle\n" if @cycle;
    }
    # Do not let a custom mapping override a named record's type as a scalar.
    for my $n (keys %records) {
        die "target mapping shadows record $n\n" if exists $spec->{types}{$n};
    }
    # Detect collisions in members after spelling conversion.
    for my $d (@{$m->{records}},@{$m->{methods}}) {
        my %seen;
        for my $f (@{$d->{fields}//$d->{args}}) {
            my $n=$name->($f->{name});
            die "target name collision $n\n" if $seen{$n}++;
        }
    }
    return $m;
}
1;
