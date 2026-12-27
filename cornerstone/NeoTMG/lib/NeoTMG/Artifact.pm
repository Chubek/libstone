package NeoTMG::Artifact;
use strict;
use warnings;
use Digest::SHA qw(sha256_hex);
use JSON::PP ();
use bytes ();

my $version='NeoTMG/artifact/1';
sub _kind { defined($_[0])&&!ref($_[0])&&$_[0]=~/\A[A-Za-z_][A-Za-z0-9_.-]*\z/ }
sub _bytes {
    my $s=$_[0];
    utf8::encode($s) if utf8::is_utf8($s);
    return $s;
}
sub _hash { sha256_hex(_bytes($_[0])) }
sub _json { JSON::PP->new->canonical->utf8->allow_nonref->encode($_[0]) }
sub register_kind {
    my ($sdk,$kind,$validator)=@_;
    die "invalid artifact schema\n" unless _kind($kind)&&ref($validator) eq 'CODE';
    die "duplicate artifact schema $kind\n" if exists $sdk->{artifact_kinds}{$kind};
    $sdk->{artifact_kinds}{$kind}=$validator;
    return $sdk;
}
sub register_contract {
    my ($sdk,$name,%spec)=@_;
    die "invalid pass contract\n" unless _kind($name);
    die "duplicate pass contract $name\n" if exists $sdk->{pass_contracts}{$name};
    for my $p (qw(input output)) {
        die "$name contract requires $p kinds\n" unless ref($spec{$p}) eq 'ARRAY'&&@{$spec{$p}};
        die "invalid $p artifact kinds\n" if grep {$_ ne '*'&&!_kind($_)} @{$spec{$p}};
    }
    die "invalid model policy\n" unless ($spec{model}//'invalidate')=~/\A(?:invalidate|preserve|replace)\z/;
    $sdk->{pass_contracts}{$name}={input=>[@{$spec{input}}],output=>[@{$spec{output}}],
        model=>$spec{model}//'invalidate'};
    return $sdk;
}
sub validate {
    my ($sdk,$a,$strict)=@_;
    die "invalid artifact: expected kind and byte data\n"
        unless ref($a) eq 'HASH'&&_kind($a->{kind})&&defined($a->{data})&&!ref($a->{data});
    die "invalid artifact schema version\n" if exists $a->{schema}&&$a->{schema} ne $version;
    die "invalid provenance array\n" if exists $a->{provenance}&&ref($a->{provenance}) ne 'ARRAY';
    my $max=$ENV{NEOTMG_MAX_ARTIFACT_BYTES}//64*1024*1024;
    die "invalid artifact byte limit\n" unless $max=~/\A[1-9][0-9]*\z/&&$max<=2**31-1;
    die "artifact byte limit\n" if bytes::length($a->{data}) > $max;
    if ($strict&&!exists $sdk->{artifact_kinds}{$a->{kind}}) {
        die "unregistered artifact kind $a->{kind}\n";
    }
    if (my $check=$sdk->{artifact_kinds}{$a->{kind}}) { $check->($a) }
    if (exists $a->{model}) { _json($a->{model}) } # no cycles or opaque handles
    return $a;
}
sub typed {
    my ($sdk,$a)=@_;
    validate($sdk,$a,1);
    return {%$a,schema=>$version,provenance=>[
        @{$a->{provenance}//[]},
        {operation=>'source',kind=>$a->{kind},sha256=>_hash($a->{data})}
    ]};
}
sub _accept {
    my ($k,$types)=@_;
    scalar grep {$_ eq '*' || $_ eq $k} @$types;
}
sub pipeline {
    my ($sdk,$artifact,$passes,$sink)=@_;
    die "invalid pipeline stage list\n" unless ref($passes) eq 'ARRAY';
    my $strict=ref($artifact) eq 'HASH'&&exists($artifact->{schema});
    validate($sdk,$artifact,$strict);
    for my $spec (@$passes) {
        die "invalid stage specification\n" unless defined($spec)&&!ref($spec);
        my ($name,$arg)=split /:/,$spec,2;
        my $contract=$sdk->{pass_contracts}{$name};
        die "typed pipeline requires a declared contract for $name\n" if $strict&&!$contract;
        die "$name rejects input kind $artifact->{kind}\n"
            if $contract&&!_accept($artifact->{kind},$contract->{input});
        my ($old_kind,$old_data)=@$artifact{qw(kind data)};
        my $old_model=exists($artifact->{model})?_json($artifact->{model}):undef;
        my @history=@{$artifact->{provenance}//[]};
        # Give the pass its own top-level envelope and detached structured model.
        my $input={%$artifact};
        $input->{model}=JSON::PP::decode_json($old_model) if defined $old_model;
        my $next=$sdk->call(pass=>$name,$input,$arg);
        validate($sdk,$next,$strict);
        die "$name returned undeclared output kind $next->{kind}\n"
            if $contract&&!_accept($next->{kind},$contract->{output});
        $next={%$next};
        my $changed=$old_data ne $next->{data}||$old_kind ne $next->{kind};
        my $policy=$contract?$contract->{model}:'invalidate';
        if ($changed && $policy eq 'invalidate' && defined($old_model) &&
            exists($next->{model}) && _json($next->{model}) eq $old_model) {
            delete $next->{model};
        }
        if ($policy eq 'replace' && (!exists $next->{model} ||
                ($changed&&defined($old_model)&&_json($next->{model}) eq $old_model))) {
            die "$name failed to replace its structured model\n";
        }
        if ($strict) {
            $next->{schema}=$version;
            $next->{provenance}=[@history,{operation=>$name,argument=>$arg,
                input_kind=>$old_kind,input_sha256=>_hash($old_data),
                output_kind=>$next->{kind},output_sha256=>_hash($next->{data})}];
        }
        $artifact=$next;
    }
    if (defined $sink) {
        my ($name,$arg)=split /:/,$sink,2;
        $sdk->call(sink=>$name,$artifact,$arg);
    }
    return $artifact;
}
sub install {
    my ($sdk)=@_;
    my $none=sub {};
    for my $kind (qw(bytes text source grammar assembly object integer scalar mlvm mull mull-graph mu3ac
                    webidl wit proto3 contract typescript manifest)) {
        register_kind($sdk,$kind,$none);
    }
    for my $kind (qw(json neo-ir ssa)) {
        register_kind($sdk,$kind,sub {
            my $j=eval { JSON::PP::decode_json($_[0]{data}) };
            die "invalid $kind artifact JSON: $@\n" if $@;
            die "$kind requires an object\n" if $kind ne 'json' && ref($j) ne 'HASH';
            if ($kind eq 'ssa') {
                die "SSA artifact requires ops or blocks\n"
                    unless ref($j->{ops}) eq 'ARRAY'||ref($j->{blocks}) eq 'ARRAY';
            }
        });
    }
    register_contract($sdk,'exec',input=>['*'],output=>['bytes']);
    register_contract($sdk,'tmg',input=>['*'],output=>['text']);
    for my $lang (qw(lua ccamr xtl txl mull)) {
        register_contract($sdk,$lang,input=>['*'],output=>['*']);
    }
    register_contract($sdk,'mlvm',input=>[qw(ssa bytes text mlvm)],output=>['mlvm']);
    register_contract($sdk,'mlvm-schema',input=>['*'],output=>['json']);
    my %outputs=(verify=>'mlvm',lower=>'mlvm',run=>'scalar',mull=>'mull',
        graph=>'mull-graph',mu3ac=>'mu3ac',assembly=>'assembly','ssa-export'=>'ssa','lower-with'=>'mlvm');
    for my $mode (sort keys %outputs) {
        register_contract($sdk,"mlvm-$mode",input=>[qw(bytes text mlvm)],output=>[$outputs{$mode}]);
    }
    # Selectors may legitimately accept extension-defined input kinds.
    register_contract($sdk,'select',input=>['*'],output=>['assembly']);
    register_contract($sdk,'assemble',input=>['assembly'],output=>['object']);
    register_contract($sdk,'native',input=>['*'],output=>['object']);
}
1;
