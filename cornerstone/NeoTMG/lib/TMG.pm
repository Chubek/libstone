package TMG;
use v5.20;
use strict;
use warnings;
no warnings 'recursion';
our $VERSION = '0.1';

# The source cursor is local to compilation. Tokens depend on context
# (e.g. << is a shift in arithmetic and a class delimiter elsewhere).
our ($src,$program);
my $name = qr/[a-zA-Z_]\w*/;
my $id = qr/(?:$name|\$\d+)/;
# Reset Perl's zero-length /g flag between consecutive lookaheads.
sub skip {
    pos($src)=pos($src)//0;
    $src =~ /\G(?:\s+|\/\*.*?\*\/)*/gcs;
    pos($src)=pos($src);
}
sub take {
    my ($re)=@_;
    skip();
    return $src =~ /\G($re)/gc ? $1 : undef;
}
sub loc {
    my ($s,$p)=@_;
    my $head=substr($s,0,$p);
    return (1+($head =~ tr/\n//)).':'.($p-rindex($head,"\n"));
}
sub bad { die 'grammar '.loc($src,pos($src)//0).": $_[0]\n" }
sub need { take($_[0]) // bad("expected ".($_[1]//$_[0])) }
sub numeral {
    my $n=need(qr/\d+\.?/,'integer');
    return 0+$n if $n =~ s/\.$//;
    bad("invalid octal $n (append a dot for decimal)") if $n =~ /[89]/;
    return oct($n);
}
sub literal {
    return "\n" if take(qr/\*/);
    my $s=need(qr/<. [^>]*>/sx,'literal');
    return substr($s,1,-1);
}
sub charset {
    my $neg=!!take(qr/!/);
    my %set;
    do {
        my $s=need(qr/<<[^>]*>>>?/s,'character class');
        $set{$_}=1 for split //,substr($s,2,-2);
    } while defined take(qr/(?=<<)/);
    return ['set',\%set,$neg];
}
sub template {
    my @formal;
    if (take(qr/\(/)) {
        if (defined(my $n=take(qr/\d+/))) { @formal=reverse map {'$'.$_} 1..$n }
        else { do { push @formal,need($name,'parameter') } while take(qr/,/) }
        need(qr/\)/);
    }
    return ['named',need($name,'translation')] unless take(qr/\{/);
    my @parts;
    until (take(qr/\}/)) {
        if (defined take(qr/(?=[<*])/)) { push @parts,['text',literal()]; next }
        my $ref=need(qr/$id|\d+/,'translation reference');
        my @path;
        push @path,need(qr/\d+/) while take(qr/\./);
        my @args;
        if (take(qr/\(/)) {
            do { push @args,template() } while take(qr/,/);
            need(qr/\)/);
        }
        push @parts,['ref',$ref,\@path,\@args];
    }
    return ['body',\@formal,\@parts];
}
sub expr;
sub primary {
    if (my $op=take(qr/\+\+|--|[-!~+]/)) { return ['pre',$op,primary()] }
    if (take(qr/\(/)) { my $e=expr(); need(qr/\)/); return $e }
    return ['num',numeral()] if defined take(qr/(?=\d)/);
    my $v=['var',need($id,'variable')];
    $v=['post',$_, $v] for grep {defined} take(qr/\+\+|--/);
    return $v;
}
sub expr {
    my $a=primary();
    while (my $op=take(qr/==|!=|<=|>=|<<|>>|[-+*\/%&|^<>]/)) {
        $a=['op',$op,$a,primary()];
    }
    if (take(qr/\?(?!\s*\])/)) {
        my $b=expr(); need(qr/:/); return ['cond',$a,$b,expr()];
    }
    if (my $op=take(qr/=(?:<<|>>|[-+*\/%&|^])?/)) {
        bad('expected assignment target') unless $a->[0] eq 'var';
        return ['assign',$op,$a,expr()];
    }
    return $a;
}
sub rule;
sub arg {
    if (take(qr/\(/)) { my $r=rule(); need(qr/\)/); return ['group',$r] }
    return charset() if defined take(qr/(?=!?<<[^>]*>>)/);
    return ['num',numeral()] if defined take(qr/(?=\d)/);
    return ['lit',literal()] if defined take(qr/(?=[<*])/);
    return ['id',need($id,'argument')];
}
sub element {
    my $e;
    if (take(qr/=/)) { $e=['out',template()] }
    elsif (take(qr/\[/)) {
        $e=['calc',expr(),take(qr/\?/)];
        need(qr/\]/);
    } elsif (defined take(qr/(?=\()/)) { $e=arg() }
    elsif (defined take(qr/(?=[<*])/)) { $e=['lit',literal()] }
    else {
        my $n=need($id,'parsing action');
        my (@args,@locals);
        if ($src =~ /\G\(/gc) {
            unless (take(qr/\)/)) {
                unless (defined take(qr/(?=:)/)) {
                    do { push @args,arg() } while take(qr/,/);
                }
                if ($n eq 'proc' && take(qr/:/)) {
                    do { push @locals,need($name) } while take(qr/,/);
                }
                need(qr/\)/);
            }
        }
        $e=['call',$n,\@args,\@locals];
    }
    my ($branch,$to,$alias);
    if ($branch=take(qr/[\\\/]/)) { $to=need($id,'branch target') }
    if (take(qr/\./)) {
        $alias=$src =~ /\G($name)/gc ? $1 : $e->[1];
    }
    return [$e,$branch,$to,$alias];
}
sub rule {
    my @choices;
    do {
        my @seq;
        until (defined take(qr/(?=[;|)]|$name\s*:)/)) { push @seq,element() }
        push @choices,\@seq;
    } while take(qr/\|/);
    return \@choices;
}
sub new {
    my ($class,$source)=@_;
    local $src=$source;
    local $program=bless {rules=>{},templates=>{},data=>{}},$class;
    my %seen;
    while (1) {
        skip(); last if pos($src)==length($src);
        my $n=need($name,'statement label'); need(qr/:/);
        bad("duplicate label $n") if $seen{$n}++;
        if (defined take(qr/(?=!?<<[^>]*>>)/)) { $program->{data}{$n}=charset() }
        elsif (defined take(qr/(?=\d)/)) { $program->{data}{$n}=['num',numeral()] }
        elsif (defined take(qr/(?=\{|[(][^()]*[)]\s*\{)/)) { $program->{templates}{$n}=template() }
        else {
            $program->{start}//=$n;
            my $r=$program->{rules}{$n}=rule();
            if ($src =~ /\G($name)\s*:/gc) {
                pos($src)=$-[1];
                push @{$r->[-1]},[['call','goto',[['id',$1]],[]]];
                next;
            }
        }
        need(qr/;/);
    }
    bad('missing parsing rule') unless defined $program->{start};
    return $program;
}

# Dynamic bindings isolate invocations, including nested calls.
our ($vm,$frame,$ignore);
sub tick { die "TMG step limit exceeded\n" if --$vm->{steps}<0 }
sub resolve {
    my ($a)=@_;
    # A parsing argument closes over the caller's parameters.
    return ['group',$a->[1],{%{$frame->{env}}}] if $a->[0] eq 'group' && !defined $a->[2];
    return $a unless $a->[0] eq 'id';
    return $frame->{env}{$a->[1]} // $a;
}
sub variable {
    my ($a)=@_;
    die "expected variable\n" unless $a->[0] eq 'id';
    return $a->[1];
}
sub value {
    my ($a)=@_;
    return $a->[1] if $a->[0] eq 'num';
    return $a if $a->[0] eq 'set';
    my $k=variable($a);
    return $vm->{vars}{$k} // die "undefined variable $k\n";
}
my %ops=(
    '+' => sub { $_[0]+$_[1] }, '-' => sub { $_[0]-$_[1] },
    '*' => sub { $_[0]*$_[1] }, '/' => sub { int($_[0]/$_[1]) },
    '%' => sub { $_[0]%$_[1] }, '|' => sub { $_[0]|$_[1] },
    '&' => sub { $_[0]&$_[1] }, '^' => sub { $_[0]^$_[1] },
    '<<'=> sub { $_[0]<<$_[1] }, '>>'=> sub { $_[0]>>$_[1] },
    '==' => sub { $_[0]==$_[1] }, '!=' => sub { $_[0]!=$_[1] },
    '<=' => sub { $_[0]<=$_[1] }, '>=' => sub { $_[0]>=$_[1] },
    '<' => sub { $_[0]<$_[1] }, '>' => sub { $_[0]>$_[1] },
);
sub calc {
    my ($kind,$op,$a,$b)=@{$_[0]};
    return $op if $kind eq 'num';
    return value(resolve(['id',$op])) if $kind eq 'var';
    return calc($op) ? calc($a) : calc($b) if $kind eq 'cond';
    if ($kind eq 'op') {
        my $left=calc($a); my $right=calc($b);
        return 0+$ops{$op}->($left,$right);
    }
    if ($kind eq 'pre' && length($op)==1) {
        my $v=calc($a);
        return $op eq '-' ? -$v : $op eq '!' ? 0+!$v : $op eq '~' ? ~int($v) : $v;
    }
    die "expected variable\n" unless $a->[0] eq 'var';
    my $k=variable(resolve(['id',$a->[1]]));
    my $old=$vm->{vars}{$k}//0;
    my $v;
    if ($kind eq 'assign') {
        $v=calc($b);
        $v=$ops{substr($op,1)}->($old,$v) if $op ne '=';
    } else { $v=$old+($op eq '++' ? 1 : -1) }
    $vm->{vars}{$k}=$v;
    return $kind eq 'post' ? $old : $v;
}

# Bundles retain the sequence of delivered translations. A template at
# index i can refer to an earlier delivery i-n without copying its text.
sub render {
    my ($item,$list,$i,$args,$env)=@_;
    tick();
    local $vm->{level}=$vm->{level}+1;
    die "translation nesting limit\n" if $vm->{level}>2048;
    my ($type,$x,$y)=@$item;
    return $x if $type eq 'text';
    return render($x->[-1],$x,$#$x,$args,{}) if $type eq 'bundle';
    return render($program->{templates}{$x}//die("unknown translation $x\n"),$list,$i,$args,$env) if $type eq 'named';
    return render($x,$list,$i,$args,{%$env,%$y}) if $type eq 'alias';
    return render(@$x) if $type eq 'thunk';
    die "translation argument count mismatch\n" unless @$args==@$x;
    my %scope=%$env;
    for my $j (0..$#$args) {
        $scope{$x->[$j]}=$scope{'$'.(@$args-$j)}=$args->[$j];
    }
    my $out='';
    for my $part (@$y) {
        if ($part->[0] eq 'text') { $out.=$part->[1]; next }
        my (undef,$key,$path,$params)=@$part;
        my @actual=map { ['thunk',[$_,$list,$i,[],\%scope]] } @$params;
        my ($target,$items,$index)=(undef,$list,$i);
        if ($key =~ /^\d+$/ || defined($scope{$key}) && !ref($scope{$key})) {
            $index=$key =~ /^\d+$/ ? $i-$key : $scope{$key};
            die "invalid translation reference $key\n" if $index<0 || $index>$#$list;
            $target=$list->[$index];
        } else { $target=$scope{$key}//['named',$key] }
        for my $j (@$path) {
            die "invalid bundle path\n" unless $target->[0] eq 'bundle' || !$j;
            next unless $target->[0] eq 'bundle';
            $items=$target->[1]; $index=$#$items-$j;
            die "invalid bundle index $j\n" if $index<0;
            $target=$items->[$index];
        }
        $out.=render($target,$items,$index,\@actual,\%scope);
    }
    return $out;
}
sub deliver { push @{$frame->{list}},$_[0]; return 1 }
sub matches {
    my ($c,$ch)=@_;
    return 0 unless length $ch;
    die "expected character class\n" unless ref($c) && $c->[0] eq 'set';
    return !!$c->[1]{$ch} != !!$c->[2];
}
sub peek { substr($vm->{input},$vm->{pos},1) }
sub advance { ++$vm->{pos} while $ignore && matches($ignore,peek()) }
sub miss {
    my ($what)=@_;
    if ($vm->{pos}>$vm->{far}) { $vm->{far}=$vm->{pos}; $vm->{expected}={} }
    $vm->{expected}{$what}=1 if $vm->{pos}==$vm->{far};
    return 0;
}
sub invoke;
sub savevars {
    for my $key (@_) {
        $frame->{saved}{$key}=$vm->{vars}{$key} unless exists $frame->{saved}{$key};
    }
}
my %arity=(
    (map { $_=>0 } qw(succ fail smark scopy eof bundle emit stack accept)),
    (map { $_=>1 } qw(goto ignore any string char size octal decimal reduce table discard parse diag params append unstack)),
    (map { $_=>2 } qw(enter find getnam)),
);
sub action {
    my ($kind,$n,$args,$locals)=@{$_[0]};
    if ($kind eq 'lit') {
        advance();
        return miss("<$n>") unless substr($vm->{input},$vm->{pos},length $n) eq $n;
        $vm->{pos}+=length $n; return 1;
    }
    return deliver(['alias',$n,{%{$frame->{aliases}}}]) if $kind eq 'out';
    if ($kind eq 'calc') { my $v=calc($n); return !$args || $v }
    my $target=$kind eq 'group' ? $_[0] : resolve(['id',$n]);
    my @a=map { resolve($_) } @{$args//[]};
    $n=$target->[0] eq 'id' ? $target->[1] : '';
    die "$n expects $arity{$n} argument(s)\n" if exists $arity{$n} && @a!=$arity{$n};
    my $list=$frame->{list};
    if ($n eq 'proc' || $n eq 'params') {
        my $count=$n eq 'proc' ? scalar(@a) : value($a[0]);
        die "too few arguments\n" if $count>@{$frame->{args}};
        for my $j (1..$count) {
            my $arg=pop @{$frame->{args}};
            $frame->{env}{'$'.$j}=$arg;
            $frame->{env}{$a[-$j][1]}=$arg if $n eq 'proc';
        }
        savevars(@$locals); return 1;
    }
    if ($n eq 'push') {
        my $num=value(shift @a); die "push count mismatch\n" unless $num==@a;
        savevars(map { variable($_) } @a); return 1;
    }
    return 1 if $n eq 'succ';
    return 0 if $n eq 'fail';
    if ($n eq 'goto') { $frame->{jump}=$a[0]; return 1 }
    if ($n eq 'ignore') { $ignore=value($a[0]); return 1 }
    if ($n eq 'append') {
        die "append requires a literal\n" unless $a[0][0] eq 'lit';
        $vm->{word}.=$a[0][1]; return 1;
    }
    if ($n eq 'smark') { advance(); $vm->{word}=''; return 1 }
    if ($n eq 'scopy') { return deliver(['text',$vm->{word}]) }
    if ($n eq 'size') { $vm->{vars}{variable($a[0])}=length $vm->{word}; return 1 }
    if ($n eq 'eof') { advance(); return !length(peek()) || miss('end of input') }
    if ($n eq 'char') {
        return miss('character') unless length(peek());
        $vm->{vars}{variable($a[0])}=ord(peek()); ++$vm->{pos}; return 1;
    }
    if ($n eq 'any' || $n eq 'string') {
        my $set=value($a[0]);
        while (1) {
            advance();
            last unless matches($set,peek());
            $vm->{word}.=peek(); ++$vm->{pos};
            return 1 if $n eq 'any';
        }
        return $n eq 'string' || miss($a[0][0] eq 'id' ? $a[0][1] : 'character class');
    }
    if ($n eq 'octal' || $n eq 'decimal') {
        return deliver(['text',sprintf($n eq 'octal' ? '%o' : '%d',value($a[0]))]);
    }
    my $stack=$frame->{stack};
    if ($n eq 'stack') {
        push @$stack,[$frame->{label},scalar @$list]; return 1;
    }
    if ($n eq 'gotab') {
        die "gotab expects pairs\n" if !@a || @a%2;
        die "empty state stack\n" unless @$stack;
        while (@a) {
            my ($state,$dest)=splice @a,0,2;
            if ($state->[1] eq '0' || $state->[1] eq $stack->[-1][0]) {
                $frame->{jump}=$dest; return 1;
            }
        }
        die "no matching gotab destination\n";
    }
    if ($n eq 'accept') { @$stack=(); $n='bundle' }
    if ($n eq 'unstack') {
        my $pop=value($a[0]);
        die "state stack underflow\n" if $pop<0 || $pop>=@$stack;
        splice @$stack,-$pop if $pop;
        @a=(['num',@$list-$stack->[-1][1]]);
        $n='reduce';
    }
    if ($n eq 'bundle' || $n eq 'reduce') {
        my $count=$n eq 'bundle' ? scalar(@$list) : value($a[0]);
        die "invalid reduction\n" if $count<0 || $count>@$list;
        return 1 unless $count;
        my @tail=splice @$list,-$count;
        $frame->{aliases}={};
        return deliver(['bundle',\@tail]);
    }
    if ($n eq 'emit') {
        die "emit without translation\n" unless @$list;
        $vm->{output}.=render($list->[-1],$list,$#$list,[],{});
        pop @$list; return 1;
    }
    if ($n =~ /^(table|enter|find|getnam|discard)$/) {
        my $key=variable($a[0]);
        if ($n eq 'table') { $vm->{vars}{$key}={names=>[undef],index=>{}}; return 1 }
        my $t=$vm->{vars}{$key};
        die "invalid table $key\n" unless ref($t) eq 'HASH';
        if ($n eq 'discard') { delete $vm->{vars}{$key}; return 1 }
        if ($n eq 'getnam') {
            return deliver(['text',$t->{names}[value($a[1])]//die "bad table index\n"]);
        }
        my $s=$vm->{word}; return 0 unless length $s;
        unless (exists $t->{index}{$s}) {
            return 0 if $n eq 'find';
            $t->{index}{$s}=scalar @{$t->{names}}; push @{$t->{names}},$s;
        }
        $vm->{vars}{variable($a[1])}=$t->{index}{$s}; return 1;
    }
    # Extensions get a detached view. A rejected action consumes nothing.
    if (length($n) && (my $fn=$vm->{actions}{$n})) {
        my @values=map { $_->[0] eq 'lit' ? $_->[1] : value($_) } @a;
        my $reply=$fn->({word=>$vm->{word},input=>$vm->{input},
                         pos=>$vm->{pos},state=>$vm->{state}},@values);
        return miss($n) unless defined $reply;
        my $len=$reply->{consume}//0;
        die "invalid consumption by $n\n" unless $len =~ /^\d+\z/ && $vm->{pos}+$len<=length $vm->{input};
        $vm->{pos}+=$len;
        $vm->{word}=$reply->{word} if exists $reply->{word};
        return deliver(['text',$reply->{text}]) if defined $reply->{text};
        return 1;
    }
    my $print=$n eq 'parse' || $n eq 'diag';
    my ($ok,$result)=$print ? invoke($a[0],[]) : invoke($target,\@a);
    return $ok unless $ok && $result;
    if ($print) {
        $vm->{$n eq 'diag' ? 'diagnostic' : 'output'}.=render($result,[],0,[],{});
        return 1;
    }
    return deliver($result);
}
sub execute {
    my ($target)=@_;
    RULE: while (1) {
        $frame->{label}=$target->[0] eq 'id' ? $target->[1] : '(group)';
        my $rule=$target->[0] eq 'group' ? $target->[1] :
            $program->{rules}{$target->[1]}//die "undefined rule $target->[1]\n";
        print STDERR "at $vm->{pos}  ",($target->[0] eq 'group' ? '(group)' : $target->[1]),"\n" if $vm->{trace};
        # proc declares the whole rule and does not commit its first choice.
        my $first=$rule->[0][0];
        my $decl=$first && $first->[0][0] eq 'call' && $first->[0][1] eq 'proc';
        action($first->[0]) if $decl;
        CHOICE: for my $seq (@$rule) {
            my $begin=($decl && $seq==$rule->[0]) ? 1 : 0;
            for my $i ($begin..$#$seq) {
                tick();
                my ($e,$branch,$to,$alias)=@{$seq->[$i]};
                my $start=$vm->{pos};
                my $ok=action($e);
                $vm->{pos}=$start unless $ok;
                $frame->{aliases}{$alias}=$#{$frame->{list}} if defined($alias) && $ok;
                if ($branch && (!!$ok == ($branch eq '\\'))) {
                    $target=resolve(['id',$to]); next RULE;
                }
                if ($frame->{jump}) { $target=delete $frame->{jump}; next RULE }
                next if $ok || $branch;
                next CHOICE if $i==$begin;
                return 0;
            }
            return 1;
        }
        return 0;
    }
}
sub invoke {
    my ($target,$args)=@_;
    my $start=$vm->{pos};
    local $ignore=$ignore;
    local $vm->{depth}=$vm->{depth}+1;
    die "rule nesting limit (possible left recursion)\n" if $vm->{depth}>1024;
    my $env=$target->[0] eq 'group' ? ($target->[2]//{%{$frame->{env}}}) : {};
    local $frame={stack=>[],list=>[],args=>$args,env=>$env,saved=>{},aliases=>{}};
    my $ok=execute($target);
    $vm->{vars}{$_}=$frame->{saved}{$_} for keys %{$frame->{saved}};
    $vm->{pos}=$start unless $ok;
    return ($ok,$ok && @{$frame->{list}} ? ['bundle',$frame->{list}] : undef);
}
sub run {
    my ($self,$input,%opt)=@_;
    local $program=$self;
    local $ignore;
    local $vm={actions=>$opt{actions}//{},state=>{},input=>$input,pos=>0,far=>0,expected=>{},word=>'',vars=>{},
              output=>'',diagnostic=>'',depth=>0,level=>0,
              steps=>$opt{steps}//1_000_000,trace=>$opt{trace}};
    for my $k (keys %{$self->{data}}) { $vm->{vars}{$k}=value($self->{data}{$k}) }
    my ($ok,$result)=invoke(['id',$opt{start}//$self->{start}],[]);
    $ok=miss('end of input') if $ok && $opt{full} && $vm->{pos}<length $input;
    if ($ok && $result && $opt{render}) { $vm->{output}.=render($result,[],0,[],{}) }
    my $error='input '.loc($input,$vm->{far}).': expected '.
        (join(' or ',sort keys %{$vm->{expected}}) || 'successful rule');
    return {ok=>!!$ok,output=>$vm->{output},diagnostic=>$vm->{diagnostic},
            consumed=>$vm->{pos},error=>$ok ? undef : $error};
}
1;
