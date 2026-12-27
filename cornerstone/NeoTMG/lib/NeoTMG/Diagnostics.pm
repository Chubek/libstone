package NeoTMG::Diagnostics;
use strict;
use warnings;
use NeoTMG::Process ();
use Scalar::Util qw(blessed weaken);
use bytes ();

sub _hex { unpack 'H*',$_[0] }
sub _raw {
    my ($s)=@_;
    utf8::encode($s) if utf8::is_utf8($s);
    return $s;
}
sub _offset {
    my ($source,$row,$column)=@_;
    return 0 unless $row>0 && $column>0;
    my $offset=0;
    for (1..$row-1) {
        my $newline=index($source,"\n",$offset);
        return length($source) if $newline<0;
        $offset=$newline+1;
    }
    $offset+=$column-1;
    return $offset<=length($source)?$offset:length($source);
}
sub _token_span {
    my ($source,$diag)=@_;
    my $begin=$diag->{offset}//0;
    my $end=$diag->{end}//$begin;
    $begin=length($source) if $begin>length($source);
    $end=$begin if $end<$begin;
    $end=length($source) if $end>length($source);
    my $name=$diag->{name}//'';
    # Only authorize a concrete text suggestion when the diagnostic span
    # contains exactly one occurrence of the missing rule identifier.
    if ($diag->{code} eq 'undefined-rule' && $name=~/\A[A-Za-z_]\w*\z/a && $end>$begin) {
        my $region=substr($source,$begin,$end-$begin);
        my @hits;
        while ($region=~/(?<![A-Za-z0-9_])\Q$name\E(?![A-Za-z0-9_])/g) {
            push @hits,[$begin+$-[0],$begin+$+[0]];
        }
        return (@{$hits[0]},$name) if @hits==1;
    }
    return ($begin,$end,'');
}
sub collect {
    my ($sdk,$source)=@_;
    my $compiler=eval {$sdk->compile($source)};
    if ($compiler) { return $compiler->analysis }
    my $error=$@;
    return $error->report if blessed($error)&&$error->isa('TMG::LinkFailure');
    # Syntax and directive errors predate the static-link report. Preserve
    # the exact location and original message without pretending they have
    # a repairable token span.
    if ("$error"=~/\Agrammar (\d+):(\d+): (.*)/s) {
        my ($row,$column,$message)=($1,$2,$3);
        $message=~s/\n\z//;
        my $offset=_offset($source,$row,$column);
        return {diagnostics=>[{severity=>'error',code=>'grammar-syntax',message=>$message,
            offset=>$offset,end=>$offset,rule=>''}],rule_arities=>{}};
    }
    die $error;
}
sub render {
    my ($sdk,$source,$path,$format)=@_;
    die "invalid diagnostic format\n" unless $format eq 'json'||$format eq 'text';
    die "grammar source must be a scalar\n" unless defined($source)&&!ref($source);
    $source=_raw($source); $path=_raw($path//'<grammar>');
    die "grammar snapshot exceeds 8 MiB\n" if length($source)>8*1024*1024;
    my $report=collect($sdk,$source);
    my $names=$report->{rule_arities}//{};
    my @names=sort keys %$names;
    # Bound candidate search; diagnostic rendering does not invent a
    # candidate for omitted names.
    splice @names,4096 if @names>4096;
    my @diagnostics=@{$report->{diagnostics}};
    die "grammar diagnostic report exceeds 1000 entries\n" if @diagnostics>1000;
    my $packet=join("\n",'NTMG-DIAG/1',_hex($path),_hex($source),scalar(@names))."\n";
    for my $name (@names) { $packet.=join("\t",_hex($name),$names->{$name}//'-')."\n" }
    $packet.=scalar(@diagnostics)."\n";
    for my $diag (@diagnostics) {
        my ($begin,$end,$spelling)=_token_span($source,$diag);
        $packet.=join("\t",$diag->{severity},_hex(_raw($diag->{code})),_hex(_raw($diag->{message})),
            $begin,$end,_hex(_raw($diag->{rule}//'')),_hex($spelling),$diag->{expected_arity}//'-')."\n";
    }
    my $bridge=$ENV{NEOTMG_DIAGNOSTICS}//"$sdk->{root}/build/neo-diagnostics";
    die "Firestone diagnostic bridge unavailable; build neo-diagnostics\n" unless -x $bridge;
    return NeoTMG::command($packet,$bridge,$format);
}
sub install {
    my ($sdk)=@_;
    my $weak=$sdk; weaken($weak);
    for my $format (qw(json text)) {
        my $name=$format eq 'json'?'grammar-diagnostics':'grammar-diagnostics-text';
        $sdk->register(pass=>$name=>sub {
            my ($artifact,$path)=@_;
            return {kind=>$format,data=>render($weak,$artifact->{data},$path,$format)};
        });
        $sdk->register_pass_contract($name,input=>[qw(grammar source text bytes)],output=>[$format]);
    }
    return $sdk;
}
1;
