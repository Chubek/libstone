package NeoTMG::IDLGen;
use strict;
use warnings;
use NeoTMG::IDL;
use JSON::PP;
use Scalar::Util qw(weaken);

# Specs are data. More elaborate emitters can register a generator directly.
sub fill {
    my ($tmpl,$vars)=@_;
    die "missing template\n" unless defined $tmpl;
    $tmpl=~s/\{(\w+)\}/exists $vars->{$1} ? $vars->{$1} : die "unknown placeholder {$1}\n"/ge;
    return $tmpl;
}
sub generate {
    my ($spec,$m)=@_;
    my $name=sub {
        my ($n)=@_;
        if (($spec->{case}//'') eq 'kebab') {
            $n=~s/([a-z0-9])([A-Z])/$1-$2/g;
            $n=lc $n; $n=~s/_/-/g;
            die "invalid WIT name $n\n" unless $n=~/^[a-z][a-z0-9]*(?:-[a-z][a-z0-9]*)*$/;
            $n="%$n" if $n=~/^(record|world|type|package|interface|import|export|func|use|enum|list|option|result|variant|resource|string|bool|u32|u64)$/;
        }
        return $n;
    };
    my $type=sub { $spec->{types}{$_[0]}//$name->($_[0]) };
    my %vars=(module=>$name->($m->{name}),records=>'',methods=>'',requests=>'');
    my %taken;
    for my $mode (qw(records methods)) {
        for my $d (@{$m->{$mode}}) {
            my $n=$name->($d->{name});
            die "target name collision $n\n" if $taken{$n}++;
            my %v=(name=>$n,module=>$vars{module});
            my $is_fn=$mode eq 'methods';
            my @parts;
            my %seen;
            for my $p (@{$d->{fields}//$d->{args}}) {
                my $field=$name->($p->{name});
                die "target name collision $field\n" if $seen{$field}++;
                push @parts,fill($spec->{$is_fn?'arg':'field'},
                    {name=>$field,type=>$type->($p->{type}),index=>1+@parts});
            }
            if ($is_fn) {
                $v{args}=join($spec->{arg_sep}//', ',@parts);
                $v{type}=$type->($d->{type});
                $v{conditions}=join('',map {" requires $_->[1] != 0"} grep {$_->[0] eq 'require'} @{$d->{code}//[]});
                if (exists $spec->{request}) {
                    for my $suffix (qw(Request Response)) {
                        die "generated message name collision\n" if $taken{$n.$suffix}++;
                    }
                    $vars{requests}.=fill($spec->{request},\%v);
                }
                $vars{methods}.=fill($spec->{method},\%v);
            } else {
                $v{fields}=join($spec->{field_sep}//'',@parts);
                $vars{records}.=fill($spec->{record},\%v);
            }
        }
    }
    return fill($spec->{document},\%vars);
}
sub install_spec {
    my ($sdk,$spec)=@_;
    for (qw(name document record field method arg types)) {
        die "missing spec key $_\n" unless exists $spec->{$_};
    }
    die "invalid types map\n" unless ref($spec->{types}) eq 'HASH';
    $sdk->register(generator=>$spec->{name}=>sub {
        my ($m)=@_;
        return {kind=>$spec->{name},data=>generate($spec,$m),marker=>$spec->{comment}//'//'};
    });
}
sub {
    my ($sdk,$dir)=@_;
    weaken($sdk);
    my $scanner=NeoTMG::read_file("$dir/tokens.t");
    $sdk->register(frontend=>neo=>sub { NeoTMG::IDL::parse($sdk,$scanner,$_[0]) });
    $sdk->register(frontend=>json=>sub { decode_json($_[0]) });
    $sdk->register(validator=>idl=>\&NeoTMG::IDL::validate);
    opendir my $dh,"$dir/specs" or die "$!\n";
    for my $path (sort grep {/\.json$/} readdir $dh) {
        install_spec($sdk,decode_json(NeoTMG::read_file("$dir/specs/$path")));
    }
    $sdk->register(generator=>json=>sub {
        return {kind=>'json',data=>NeoTMG::json($_[0]),plain=>1};
    });
    $sdk->register(pass=>'idl-ir'=>sub {
        my ($a)=@_;
        my $m=NeoTMG::IDL::decode($a->{data});
        return {kind=>'neo-ir',data=>NeoTMG::json($m),model=>$m};
    });
    $sdk->register(pass=>'idlgen'=>sub {
        my ($a,$target)=@_;
        die "expected output target\n" unless defined($target) && $target ne "idlgen";
        my $m=NeoTMG::IDL::validate(decode_json($a->{data}));
        my $out=$sdk->call(generator=>$target,$m);
        return {%$out,model=>$m};
    });
    $sdk->register(generator=>idlgen=>sub {
        my ($src,$opt)=@_;
        die "expected output target\n" unless defined($opt->{target}) && $opt->{target} ne "idlgen";
        my $m=$sdk->call(frontend=>$opt->{frontend}//'neo',$src);
        $sdk->call(validator=>'idl',$m);
        $_->($m) for @{$opt->{checks}//[]};
        my $a=$sdk->call(generator=>$opt->{target},$m);
        $a->{model}=$m;
        if (!$opt->{plain} && !$a->{plain}) {
            $a->{data}=NeoTMG::IDL::encode($m,$a->{data},$a->{marker}//'//');
        }
        return $a;
    });
};
