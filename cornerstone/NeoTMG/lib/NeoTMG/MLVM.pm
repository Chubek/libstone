package NeoTMG::MLVM;
use strict;
use warnings;
use JSON::PP ();
use Scalar::Util qw(weaken);

my $identifier=qr/[A-Za-z_][A-Za-z_0-9]*/;
my $qualified=qr/$identifier(?:\.$identifier)+/;
my $type=qr/$identifier(?:\.$identifier)*/;
my %reserved=map {$_=>1} qw(neoint arith func);

sub _list {
    my ($value,$pattern,$name)=@_;
    die "MLVM $name must be an array\n" unless ref($value) eq 'ARRAY' && @$value<=256;
    die "MLVM invalid $name\n" if grep {!defined($_)||ref($_)||$_!~/\A$pattern\z/} @$value;
    [@$value];
}
sub register_dialect {
    my ($sdk,$schema)=@_;
    die "MLVM dialect descriptor must be an object\n" unless ref($schema) eq 'HASH';
    my $name=$schema->{namespace};
    die "MLVM invalid namespace\n" unless defined($name)&&!ref($name)&&$name=~/\A$identifier\z/;
    die "MLVM duplicate dialect $name\n" if $reserved{$name} || exists $sdk->{mlvm_dialects}{$name};
    die "MLVM dialect limit\n" if keys(%{$sdk->{mlvm_dialects}//{}})>=64;
    my $ops=$schema->{operations};
    die "MLVM operations must be a nonempty array\n" unless ref($ops) eq 'ARRAY'&&@$ops&&@$ops<=256;
    my (%seen,@ops);
    for my $op (@$ops) {
        die "MLVM operation must be an object\n" unless ref($op) eq 'HASH';
        my $n=$op->{name};
        die "MLVM invalid operation name in $name\n" unless defined($n)&&!ref($n)&&$n=~/\A\Q$name\E\.$identifier(?:\.$identifier)*\z/;
        die "MLVM duplicate operation $n\n" if $seen{$n}++;
        my $effects=_list($op->{effects},$type,'effects');
        my %effect;
        die "MLVM effects must be explicit and unique\n" if !@$effects||grep {$effect{$_}++} @$effects;
        die "MLVM pure cannot be combined with effects\n" if @$effects>1&&$effect{pure};
        my %o=(name=>$n,operands=>_list($op->{operands},$type,'operands'),
               results=>_list($op->{results},$type,'results'),effects=>$effects);
        for my $k (qw(regions successors)) {
            my $v=$op->{$k}//0;
            die "MLVM invalid $k\n" if ref($v)||$v!~/\A[0-9]+\z/||$v>256;
            $o{$k}=0+$v;
        }
        if (exists $op->{lower_to}) {
            my $target=$op->{lower_to};
            die "MLVM invalid lowering target\n" unless defined($target)&&!ref($target)&&$target=~/\A$qualified\z/;
            $o{lower_to}=$target;
        }
        push @ops,\%o;
    }
    $sdk->{mlvm_dialects}{$name}={namespace=>$name,operations=>\@ops};
    return $sdk;
}
sub dialects {
    my ($sdk)=@_;
    return [sort(keys(%reserved),keys(%{$sdk->{mlvm_dialects}//{}}))];
}
sub _wire_list { @{$_[0]} ? join(',',@{$_[0]}) : '-' }
sub request {
    my ($sdk,$module)=@_;
    die "MLVM module must be text bytes\n" if !defined($module)||ref($module)||$module=~/\0/;
    my $s="NEOMLVM/1\n";
    for my $name (sort keys %{$sdk->{mlvm_dialects}//{}}) {
        $s.="D\t$name\n";
        for my $o (@{$sdk->{mlvm_dialects}{$name}{operations}}) {
            $s.=join("\t",'O',$name,$o->{name},_wire_list($o->{operands}),_wire_list($o->{results}),
                @$o{qw(regions successors)},_wire_list($o->{effects}),$o->{lower_to}//'-')."\n";
        }
    }
    return $s."MODULE\n".$module;
}
sub bridge {
    my ($sdk,$mode,$module)=@_;
    my $exe=$ENV{NEOTMG_MLVM}//"$sdk->{root}/build/neo-mlvm";
    my @args;
    if ($mode eq 'assembly') {
        my $libdsl=$ENV{NEOTMG_LIBDSL}//"$sdk->{root}/../../firestone/libdsl";
        @args=("$libdsl/instr","$libdsl/rwbank/mull-native.sexpr");
    }
    return NeoTMG::command(request($sdk,$module),$exe,$mode,@args);
}
sub _ssa_id {
    my ($id)=@_;
    die "invalid SSA value name\n" unless defined($id)&&!ref($id)&&$id=~/\A%([0-9]+)\z/;
    return "%v$1";
}
sub ssa_module {
    my ($a)=@_;
    die "MLVM lowering expects a flat SSA artifact\n" unless $a->{kind} eq 'ssa';
    my $ir=JSON::PP::decode_json($a->{data});
    die "MLVM requires flat parameterless SSA (CFG/parameters are not flat MLVM)\n"
        unless ref($ir) eq 'HASH'&&ref($ir->{ops}) eq 'ARRAY'&&!exists($ir->{blocks})&&
        (!exists($ir->{params})||ref($ir->{params}) eq 'ARRAY'&&!@{$ir->{params}});
    die "MLVM operation limit\n" if @{$ir->{ops}}>4095;
    my $out="module {\n";
    for my $op (@{$ir->{ops}}) {
        die "invalid SSA operation\n" unless ref($op) eq 'HASH';
        my $id=_ssa_id($op->{id});
        my $name=$op->{op}//'';
        if ($name eq 'const') {
            my $v=$op->{value};
            die "invalid i64 constant\n" unless defined($v)&&!ref($v)&&$v=~/\A-?[0-9]+\z/;
            $out.="  $id = neoint.constant() [$v];\n";
        } elsif ($name=~/\A(?:add|sub|mul|sdiv|srem|eq|lt|slt)\z/) {
            die "invalid binary SSA arguments\n" unless ref($op->{args}) eq 'ARRAY'&&@{$op->{args}}==2;
            $name='lt' if $name eq 'slt';
            $out.="  $id = neoint.$name(".join(', ',map {_ssa_id($_)} @{$op->{args}}).");\n";
        } else { die "unsupported flat SSA operation $name\n" }
    }
    return $out."  neoint.return("._ssa_id($ir->{result}).");\n}\n";
}
sub install {
    my ($sdk)=@_;
    weaken($sdk);
    $sdk->register(pass=>mlvm=>sub {
        my ($a,$arg)=@_;
        die "mlvm takes no argument\n" if defined $arg;
        my $source=$a->{kind} eq 'ssa'?ssa_module($a):$a->{data};
        return {kind=>'mlvm',data=>bridge($sdk,'verify',$source)};
    });
    my %kinds=(verify=>'mlvm',lower=>'mlvm',run=>'scalar',mull=>'mull',
        graph=>'mull-graph',mu3ac=>'mu3ac',assembly=>'assembly','ssa-export'=>'ssa');
    for my $mode (sort keys %kinds) {
        $sdk->register(pass=>"mlvm-$mode"=>sub {
            my ($a,$arg)=@_;
            die "mlvm-$mode takes no argument\n" if defined $arg;
            die "mlvm-$mode expects MLVM text\n" unless $a->{kind}=~/\A(?:bytes|text|mlvm)\z/;
            return {kind=>$kinds{$mode},data=>bridge($sdk,$mode,$a->{data})};
        });
    }
    $sdk->register(pass=>'mlvm-schema'=>sub {
        my ($a,$arg)=@_;
        die "mlvm-schema takes no argument\n" if defined $arg;
        return {kind=>'json',data=>bridge($sdk,'schema','module {}')};
    });
    $sdk->register(pass=>'mlvm-lower-with'=>sub {
        my ($a,$name)=@_;
        die "mlvm-lower-with requires MLVM text and a lowering name\n"
            unless $a->{kind}=~/\A(?:bytes|text|mlvm)\z/ && defined($name);
        my $verified={kind=>'mlvm',data=>bridge($sdk,'verify',$a->{data})};
        my $lowered=$sdk->call('dialect_lowering',$name,$verified);
        die "custom MLVM lowering must return an MLVM artifact\n"
            unless ref($lowered) eq 'HASH'&&($lowered->{kind}//'') eq 'mlvm';
        return {kind=>'mlvm',data=>bridge($sdk,'verify',$lowered->{data})};
    });
}
1;
