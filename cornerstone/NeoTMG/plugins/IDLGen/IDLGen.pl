package NeoTMG::IDLGen;
use strict;
use warnings;
use NeoTMG::IDL;
use NeoTMG::IDL::Target;
use NeoTMG::IDL::Wire;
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
    NeoTMG::IDL::Target::validate($spec,$m);
    my $name=sub { NeoTMG::IDL::Target::target_name($spec,$_[0]) };
    my $type=sub { NeoTMG::IDL::Target::target_type($spec,$_[0]) };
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
            my $fields=$d->{fields}//$d->{args};
            my $ids=NeoTMG::IDL::field_ids($fields);
            for my $p (@$fields) {
                my $field=$name->($p->{name});
                die "target name collision $field\n" if $seen{$field}++;
                push @parts,fill($spec->{$is_fn?'arg':'field'},
                    {name=>$field,type=>$type->($p->{type}),index=>$ids->[@parts],ordinal=>1+@parts,id=>$ids->[@parts]});
            }
            if ($is_fn) {
                $v{args}=join($spec->{arg_sep}//', ',@parts);
                $v{type}=$type->($d->{type});
                $v{conditions}=join('',map {" requires $_ != 0"} @{NeoTMG::IDL::preconditions($d)});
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
    die "invalid profile\n" unless ref($spec) eq 'HASH';
    for (qw(name document record field method arg types)) {
        die "missing spec key $_\n" unless exists $spec->{$_};
    }
    die "invalid types map\n" unless ref($spec->{types}) eq 'HASH';
    for my $key (keys %{$spec->{types}}) {
        die "invalid type mapping $key\n" unless NeoTMG::IDL::identifier($key)
            && NeoTMG::IDL::scalar_value($spec->{types}{$key});
    }
    for my $key (qw(name document record field method arg request comment field_sep arg_sep case)) {
        next unless exists $spec->{$key};
        die "invalid profile value $key\n" unless NeoTMG::IDL::scalar_value($spec->{$key});
    }
    $sdk->register(validator=>"idl-$spec->{name}"=>sub { NeoTMG::IDL::Target::validate($spec,$_[0]) });
    $sdk->register(generator=>$spec->{name}=>sub {
        my ($m)=@_;
        return {kind=>$spec->{name},data=>generate($spec,$m),marker=>$spec->{comment}//'//'};
    });
}
sub {
    my ($sdk,$dir)=@_;
    weaken($sdk);
    my $scanner=NeoTMG::read_file("$dir/tokens.t");
    require "$dir/KrnIDL.pl";
    NeoTMG::KrnIDL::install($sdk);
    $sdk->register(frontend=>neo=>sub { NeoTMG::IDL::parse($sdk,$scanner,$_[0]) });
    $sdk->register(frontend=>json=>sub { decode_json($_[0]) });
    $sdk->register(validator=>idl=>\&NeoTMG::IDL::validate);
    opendir my $dh,"$dir/specs" or die "$!\n";
    for my $path (sort grep {/\.json$/} readdir $dh) {
        install_spec($sdk,decode_json(NeoTMG::read_file("$dir/specs/$path")));
    }
    $sdk->register(generator=>json=>sub {
        return {kind=>'json',data=>NeoTMG::json(NeoTMG::IDL::validate($_[0])),plain=>1};
    });
    $sdk->register(pass=>'idl-ir'=>sub {
        my ($a)=@_;
        my $m=NeoTMG::IDL::read_model($a->{data});
        return {kind=>'neo-ir',data=>NeoTMG::json($m),model=>$m};
    });
    $sdk->register(pass=>'idlgen'=>sub {
        my ($a,$target)=@_;
        die "expected output target\n" unless defined($target) && $target ne "idlgen";
        my $m=NeoTMG::IDL::read_model($a->{data});
        my $out=$sdk->call(generator=>$target,$m);
        return {%$out,model=>$m};
    });
    $sdk->register(pass=>'idl-wire'=>sub {
        my ($a,$call)=@_;
        my ($method,$args)=split /:/,($call//''),2;
        die "idl-wire requires METHOD:JSON-ARGS\n" unless defined($args) && length($method);
        my $m=NeoTMG::IDL::read_model($a->{data});
        my $value=NeoTMG::IDL::Wire::invoke($m,$method,decode_json($args));
        return {kind=>'json',data=>NeoTMG::json($value)};
    });
    $sdk->register(pass=>'idl-compat'=>sub {
        my ($a,$old)=@_;
        die "idl-compat requires old interface path\n" unless defined($old) && length($old);
        my $before=NeoTMG::IDL::read_model(NeoTMG::read_file($old));
        my $after=NeoTMG::IDL::read_model($a->{data});
        my $issues=NeoTMG::IDL::Wire::compatibility($before,$after);
        die "incompatible interface:\n".join("\n",@$issues)."\n" if @$issues;
        return exists($a->{model}) ? {%$a,model=>$after} : $a;
    });
    if ($sdk->can('register_pass_contract')) {
        $sdk->register_pass_contract('idl-ir',input=>['*'],output=>['neo-ir'],model=>'preserve');
        $sdk->register_pass_contract('idlgen',input=>['*'],output=>['*'],model=>'preserve');
        $sdk->register_pass_contract('idl-wire',input=>['*'],output=>['json']);
        $sdk->register_pass_contract('idl-compat',input=>['*'],output=>['*'],model=>'preserve');
    }
    $sdk->register(generator=>idlgen=>sub {
        my ($src,$opt)=@_;
        die "expected output target\n" unless defined($opt->{target}) && $opt->{target} ne "idlgen";
        my $m=$sdk->call(frontend=>$opt->{frontend}//'neo',$src);
        $sdk->call(validator=>'idl',$m);
        $_->($m) for @{$opt->{checks}//[]};
        NeoTMG::IDL::validate($m);
        my $a=$sdk->call(generator=>$opt->{target},$m);
        $a->{model}=$m;
        if (!$opt->{plain} && !$a->{plain}) {
            $a->{data}=NeoTMG::IDL::encode($m,$a->{data},$a->{marker}//'//');
        }
        return $a;
    });
};
