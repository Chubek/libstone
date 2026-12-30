package NeoTMG::KrnIDL;
use strict;
use warnings;
use JSON::PP;
use Digest::SHA qw(sha256_hex);
use NeoTMG::IDL;
sub ident { defined($_[0]) && !ref($_[0]) && $_[0] =~ /\A[A-Za-z_][A-Za-z0-9_]*\z/ }
sub wire {
    my ($t,$target)=@_;
    return undef unless ref($t) eq "HASH" && !$t->{pointers} && !$t->{has_extent};
    my $s=$t->{spelling}//"";
    return 'bool' if $s eq '_Bool' || $s eq 'bool';
    # KrnIDL/1 does not record floating-point width or representation.
    # A C float/double is not necessarily an IEEE binary32/binary64.
    return undef if $s eq 'float' || $s eq 'double';
    my $bits = $s =~ /\blong long\b/ ? $target->{long_long_bits}
              : $s =~ /\blong\b/ ? $target->{long_bits}
              : $s =~ /\bint\b/ ? $target->{int_bits} : undef;
    return undef unless defined($bits) && ($bits==32 || $bits==64)
        && $s =~ /\A(?:(?:unsigned|signed) )?(?:int|long(?: long)?(?: int)?)\z/;
    my $unsigned = $s =~ /\Aunsigned\b/ ? 1 : 0;
    return undef if !!$t->{unsigned} != $unsigned;
    return ($unsigned?'u':'i').$bits;
}
sub generate {
    my ($text)=@_;
    die "KrnIDL input exceeds limit\n" if length($text)>16*1024*1024;
    my $m=JSON::PP->new->max_depth(32)->decode($text);
    die "invalid KrnIDL input\n" unless ref($m) eq 'HASH' && ($m->{format}//'') eq 'KrnIDL-input/1'
        && ref($m->{functions}) eq 'ARRAY' && ref($m->{target}) eq 'HASH'
        && ref($m->{types}) eq 'ARRAY' && defined($m->{kernel});
    my %names; my %symbols; my @portable; my @excluded;
    for my $fn (@{$m->{functions}}) {
        die "invalid KrnIDL function\n" unless ref($fn) eq 'HASH' && ident($fn->{name})
            && ident($fn->{symbol}) && !$names{$fn->{name}}++ && !$symbols{$fn->{symbol}}++
            && $fn->{definition} && !$fn->{variadic} && ref($fn->{parameters}) eq 'ARRAY';
        my $result=wire($fn->{return_type},$m->{target});
        my @args; my $ok=defined($result) && ($fn->{call_abi}//"") eq "c-default";
        my %params; my $index=0;
        for my $p (@{$fn->{parameters}}) {
            my $n=$p->{name} || "arg".$index++;
            die "invalid parameter name\n" unless ident($n) && !$params{$n}++;
            my $w=wire($p->{type},$m->{target});
            $ok=0 unless defined $w;
            push @args,{name=>$n,type=>$w};
        }
        if($ok){push @portable,{name=>$fn->{name},type=>$result,args=>\@args}}
        else {push @excluded,{name=>$fn->{name},reason=>'requires explicit portable adapter'};}
    }
    my $name=$m->{kernel}; $name=~s/[^A-Za-z0-9_]/_/g; $name="kernel_$name" unless ident($name);
    my $neo={name=>$name,records=>[],methods=>\@portable};
    NeoTMG::IDL::validate($neo);
    my $json=JSON::PP->new->canonical->utf8;
    $m->{format}='KrnIDL/1'; $m->{portable}=$neo; $m->{portable_excluded}=\@excluded;
    $m->{interface_sha256}=sha256_hex($json->encode($m));
    return $json->encode($m);
}
sub install {
    my ($sdk)=@_;
    $sdk->register(pass=>'krnidl'=>sub {
        my ($a)=@_; return {kind=>'krnidl',data=>generate($a->{data})};
    });
    $sdk->register(pass=>'krnidl-portable'=>sub {
        my ($a)=@_; my $json=JSON::PP->new->canonical->utf8->max_depth(32);
        die "KrnIDL size limit\n" if length($a->{data})>16*1024*1024;
        my $m=$json->decode($a->{data});
        die "invalid KrnIDL\n" unless ref($m) eq 'HASH' && ($m->{format}//'') eq 'KrnIDL/1';
        my $digest=delete $m->{interface_sha256};
        die "KrnIDL digest mismatch\n" unless defined($digest) && sha256_hex($json->encode($m)) eq $digest;
        my $portable=NeoTMG::IDL::validate($m->{portable});
        return {kind=>'neo-ir',data=>NeoTMG::json($portable),model=>$portable};
    });
    if($sdk->can('register_pass_contract')) {
        $sdk->register_pass_contract('krnidl',input=>['*'],output=>['krnidl']);
        $sdk->register_pass_contract('krnidl-portable',input=>['*'],output=>['neo-ir']);
    }
}
1;
