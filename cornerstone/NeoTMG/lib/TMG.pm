package TMG;
use v5.20;
use strict;
use warnings;
use Storable qw(dclone);
use Scalar::Util qw(weaken);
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
    skip(); my $begin=pos($src);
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
        bad('implicit alias requires a named action') unless defined($alias) && !ref($alias) && $alias=~/\A$id\z/;
    }
    return [$e,$branch,$to,$alias,{offset=>$begin,end=>pos($src),location=>loc($src,$begin)}];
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
    my ($class,$source,%opt)=@_;
    die "invalid grammar source\n" unless defined($source) && !ref($source);
    die "grammar size limit exceeded\n" if length($source)>8*1024*1024;
    local $src=$source;
    local $program=bless {rules=>{},templates=>{},data=>{},spans=>{}},$class;
    my %seen;
    while (1) {
        skip(); last if pos($src)==length($src);
        my $begin=pos($src);
        my $n=need($name,'statement label'); need(qr/:/);
        $program->{spans}{$n}={offset=>$begin,location=>loc($src,$begin)};
        bad("duplicate label $n") if $seen{$n}++;
        if (defined take(qr/(?=!?<<[^>]*>>)/)) { $program->{data}{$n}=charset() }
        elsif (defined take(qr/(?=\d)/)) { $program->{data}{$n}=['num',numeral()] }
        elsif (defined take(qr/(?=\{|[(][^()]*[)]\s*\{)/)) { $program->{templates}{$n}=template() }
        else {
            $program->{start}//=$n;
            my $r=$program->{rules}{$n}=rule();
            if ($src =~ /\G($name)\s*:/gc) {
                pos($src)=$-[1];
                push @{$r->[-1]},[['call','goto',[['id',$1]],[]],undef,undef,undef,{offset=>pos($src),end=>pos($src),location=>loc($src,pos($src))}];
                next;
            }
        }
        need(qr/;/);
    }
    bad('missing parsing rule') unless defined $program->{start};
    my $entry=$opt{start}//$program->{start};
    $program->{analysis}=$program->link(start=>$entry,actions=>$opt{actions}//{},tokens=>$opt{tokens}//{});
    $program->{start}=$entry;
    if ($opt{strict_grammar}) {
        die join('',map {"grammar $_->{location}: $_->{message} [$_->{code}]\n"} @{$program->{analysis}{diagnostics}})
            if @{$program->{analysis}{diagnostics}};
    }
    $program->{ir}=$program->lower_ir;
    $program->verify_ir;
    return $program;
}

# Dynamic bindings isolate invocations, including nested calls.
our ($vm,$frame,$ignore);
sub tick { die "TMG step limit exceeded\n" if --$vm->{steps}<0 }
sub charge_scan {
    my ($count)=@_;
    die "TMG scan limit exceeded\n" if $count>$vm->{scan};
    $vm->{scan}-=$count;
}
sub append_bounded {
    my ($dest,$text,$which)=@_;
    my $remaining=$vm->{limits}{$which}-length $$dest;
    die "TMG $which limit exceeded\n" if length($text)>$remaining;
    $$dest.=$text;
}
sub append_report {
    my ($channel,$text)=@_;
    my $remaining=$vm->{limits}{output}-length($vm->{output})-length($vm->{diagnostic});
    die "TMG output limit exceeded\n" if length($text)>$remaining;
    $vm->{$channel}.=$text;
}
sub check_word {
    die "TMG word limit exceeded\n" if length($_[0])>$vm->{limits}{word};
}

sub resolve {
    my ($a)=@_;
    # A parsing argument closes over the caller's parameters.
    return [$a->[0],$a->[1],{%{$frame->{env}}}] if ($a->[0] eq 'group' || $a->[0] eq 'group_ir') && !defined $a->[2];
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
    if ($type eq 'text') {
        die "TMG output limit exceeded\n" if length($x)>$vm->{limits}{output};
        return $x;
    }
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
        if ($part->[0] eq 'text') { append_bounded(\$out,$part->[1],'output'); next }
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
        append_bounded(\$out,render($target,$items,$index,\@actual,\%scope),'output');
    }
    return $out;
}
sub deliver {
    die "TMG delivery limit exceeded\n" if --$vm->{deliveries}<0;
    push @{$frame->{list}},$_[0]; return 1;
}
sub matches {
    my ($c,$ch)=@_;
    return 0 unless length $ch;
    die "expected character class\n" unless ref($c) && $c->[0] eq 'set';
    return !!$c->[1]{$ch} != !!$c->[2];
}
sub peek { substr($vm->{input},$vm->{pos},1) }
sub advance {
    while ($ignore && matches($ignore,peek())) { charge_scan(1); ++$vm->{pos} }
}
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

# Link the grammar before execution. The linker resolves static references,
# but deliberately does not pretend to infer the effects of parameter rules,
# dynamic branches, predicates, or registered callbacks.
sub builtin {
    return exists $arity{$_[0]} || $_[0] =~ /\A(?:proc|push|gotab)\z/;
}

sub link {
    my ($self,%opt)=@_;
    my $rules=$self->{rules};
    my $entry=$opt{start}//$self->{start};
    my $actions=$opt{actions}//{};
    my $tokens=$opt{tokens}//{};
    my (@diagnostics,%formals,%counts,%edges,%jumped,%firstcall);
    my $note=sub {
        my ($severity,$code,$message,$where,$rule)=@_;
        push @diagnostics,{severity=>$severity,code=>$code,message=>$message,rule=>$rule,
            location=>$where->{location}//'1:1',offset=>$where->{offset}//0,end=>$where->{end}//$where->{offset}//0};
    };
    my $error=sub {$note->('error',@_)};
    my $warn=sub {$note->('warning',@_)};
    my $where=sub { $self->{spans}{$_[0]}//{} };
    $error->('undefined-start',"undefined rule $entry (start)",$where->($entry),$entry) unless exists $rules->{$entry};
    for my $n (sort keys %$actions) {
        $warn->('shadowed-action',"registered action $n is shadowed by a built-in",$where->($n),$n) if builtin($n);
        $warn->('shadowed-rule',"registered action $n takes precedence over rule calls",$where->($n),$n) if exists $rules->{$n} && !builtin($n);
    }
    for my $n (sort keys %$tokens) {
        $error->('token-conflict',"token conflicts with rule $n",$where->($n),$n) if exists $rules->{$n};
    }
    # Find frame parameter declarations before validating calls or jumps.
    my $find_jumps;
    $find_jumps=sub {
        my ($r)=@_;
        for my $seq (@$r) { for my $e (@$seq) {
            my ($a,$b,$to)=@$e;
            $jumped{$to}=1 if $b;
            if ($a->[0] eq 'group') { $find_jumps->($a->[1]); next }
            next unless $a->[0] eq 'call';
            my ($n,$args)=@$a[1,2];
            if ($n eq 'goto' && @$args && $args->[0][0] eq 'id') {$jumped{$args->[0][1]}=1}
            if ($n eq 'gotab') { for (my $i=1;$i<@$args;$i+=2) { $jumped{$args->[$i][1]}=1 if $args->[$i][0] eq 'id' } }
            for my $arg (@$args) { $find_jumps->($arg->[1]) if $arg->[0] eq 'group' }
        }}
    };
    my $find_jumps_owner=$find_jumps; weaken($find_jumps);
    for my $label (sort keys %$rules) {
        $find_jumps->($rules->{$label});
        my $f=$rules->{$label}[0][0];
        $counts{$label}=0;
        if (builtin($label)) {
            $warn->('shadowed-rule',"rule $label shares a built-in action name; calls prefer the built-in",$where->($label),$label);
        }
        next unless $f && $f->[0][0] eq 'call';
        my ($n,$args)=@{$f->[0]}[1,2];
        if ($n eq 'proc') {
            $counts{$label}=scalar @$args;
            for my $j (1..@$args) {
                my $a=$args->[-$j];
                if ($a->[0] ne 'id') {
                    $error->('invalid-formal','proc requires named arguments',$f->[4],$label);
                    next;
                }
                $error->('duplicate-formal',"duplicate proc argument $a->[1]",$f->[4],$label) if $formals{$label}{$a->[1]};
                $formals{$label}{$a->[1]}=$formals{$label}{'$'.$j}=1;
            }
        } elsif ($n eq 'params') {
            if (@$args==1 && $args->[0][0] eq 'num' && $args->[0][1]<=100000) {
                $counts{$label}=$args->[0][1];
                $formals{$label}{'$'.$_}=1 for 1..$counts{$label};
            } else {
                $counts{$label}=undef;
                $formals{$label}{'*'}=1; # dynamic positional binding
            }
        }
    }
    # Parameter declarations need not be the leading action in old grammars.
    # Such rules have an unknown static arity; preserve dynamic behavior.
    my $late_formals;
    $late_formals=sub {
        my ($r,$label,$top)=@_;
        for my $seq (@$r) { for my $e (@$seq) {
            my $a=$e->[0];
            if ($a->[0] eq 'group') { $late_formals->($a->[1],$label,0); next }
            next unless $a->[0] eq 'call';
            my ($n,$args)=@$a[1,2];
            if (($n eq 'proc' || $n eq 'params') && !($top && $e==$r->[0][0])) {
                $counts{$label}=undef;
                if ($n eq 'proc') {
                    for my $j (1..@$args) {
                        my $a=$args->[-$j];
                        $formals{$label}{$a->[1]}=$formals{$label}{'$'.$j}=1 if $a->[0] eq 'id';
                    }
                } else {$formals{$label}{'*'}=1}
            }
            $late_formals->($_->[1],$label,0) for grep {$_->[0] eq 'group'} @$args;
        }}
    };
    my $late_formals_owner=$late_formals; weaken($late_formals);
    $late_formals->($rules->{$_},$_,1) for sort keys %$rules;
    # Labels inside a historical fall-through frame inherit its dynamic
    # environment. Use the union of possible parameters there; never reject
    # a dynamic binding based on a guessed predecessor.
    my %shared=map { %$_ } values %formals;
    my %aliases;
    my $gather;
    $gather=sub {
        for my $seq (@{$_[0]}) { for my $e (@$seq) {
            my $a=$e->[0];
            $aliases{$e->[3]}=1 if defined $e->[3];
            if ($a->[0] eq 'group') { $gather->($a->[1]); next }
            if ($a->[0] eq 'call') { $gather->($_->[1]) for grep {$_->[0] eq 'group'} @{$a->[2]} }
        }}
    };
    my $gather_owner=$gather; weaken($gather);
    $gather->($_) for values %$rules;
    my %template_formals;
    my $gather_template;
    $gather_template=sub {
        my ($t)=@_; return unless $t->[0] eq 'body';
        $template_formals{$_}=1 for @{$t->[1]};
        $template_formals{'$'.$_}=1 for 1..@{$t->[1]};
        for my $part (@{$t->[2]}) { if ($part->[0] eq 'ref') { $gather_template->($_) for @{$part->[3]} } }
    };
    my $gather_template_owner=$gather_template; weaken($gather_template);
    $gather_template->($_) for values %{$self->{templates}};
    my $template;
    $template=sub {
        my ($t,$loc,$label,$scope,$bound)=@_;
        if ($t->[0] eq 'named') {
            $error->('undefined-template',"unknown translation $t->[1]",$loc,$label) unless exists $self->{templates}{$t->[1]};
            return;
        }
        my %scope=(%$scope,map {$_=>1} @{$t->[1]});
        $scope{'$'.$_}=1 for 1..@{$t->[1]};
        for my $part (@{$t->[2]}) {
            next if $part->[0] eq 'text';
            my (undef,$key,$path,$args)=@$part;
            if ($key=~/\A[0-9]+\z/) {
                $error->('translation-index',"invalid translation reference $key (only $bound previous deliveries)",$loc,$label)
                    if defined($bound) && $key>$bound;
            } elsif (!$scope{$key} && !$aliases{$key}) {
                if (exists $self->{templates}{$key}) {
                    my $dest=$self->{templates}{$key};
                    if ($dest->[0] eq 'body' && @{$dest->[1]}!=@$args) {
                        $error->('translation-arity',"translation $key expects ".scalar(@{$dest->[1]})." argument(s)",$loc,$label);
                    }
                } elsif (!$template_formals{$key}) {
                    $warn->('dynamic-translation',"translation reference $key cannot be resolved statically",$loc,$label);
                }
            }
            $template->($_,$loc,$label,\%scope,$bound) for @$args;
        }
    };
    my $template_owner=$template; weaken($template);
    $template->($self->{templates}{$_},$where->($_),$_,{},undef) for sort keys %{$self->{templates}};
    my $walk;
    $walk=sub {
        my ($r,$label,$scope,$exact)=@_;
        my %seen_literal;
        my $committed=0;
        my $target=sub {
            my ($n,$loc,$arity,$role)=@_;
            return if $scope->{$n} || $scope->{'*'} && $n=~/^\$\d+$/;
            if (exists $rules->{$n}) {
                $edges{$label}{$n}=1;
                if (defined($arity) && defined($counts{$n}) && $arity!=$counts{$n}) {
                    $error->('rule-arity',"rule $n expects $counts{$n} argument(s), got $arity",$loc,$label);
                }
            } else {
                $error->('undefined-rule',"undefined rule $n ($role)",$loc,$label);
                $diagnostics[-1]{name}=$n;
                $diagnostics[-1]{expected_arity}=$arity if defined $arity;
            }
        };
        for my $ci (0..$#$r) {
            my $seq=$r->[$ci];
            my $depth=$exact ? 0 : undef;
            my $first=$seq->[0];
            $first=$seq->[1] if $first && $first->[0][0] eq 'call' && $first->[0][1] eq 'proc';
            $warn->('unreachable-alternative','later alternative cannot be reached after unconditional commitment',
                $first ? $first->[4] : $where->($label),$label) if $committed;
            $committed=1 if !$first || !$first->[1] &&
                ($first->[0][0] eq 'out' ||
                 $first->[0][0] eq 'group' && @{$first->[0][1]} && !@{$first->[0][1][0]} ||
                 $first->[0][0] eq 'call' && $first->[0][1] eq 'succ' && !$scope->{succ});
            if ($first && $first->[0][0] eq 'lit' && !$first->[1]) {
                my $lit=$first->[0][1];
                for my $previous (sort keys %seen_literal) {
                    if (index($lit,$previous)==0 || index($previous,$lit)==0) {
                        $warn->('commit-prefix',"alternatives have overlapping first literals; TMG commits after first success",$first->[4],$label);
                        last;
                    }
                }
                $seen_literal{$lit}=1;
            }
            for my $e (@$seq) {
                my ($a,$branch,$to,$alias,$loc)=@$e;
                $loc//=$where->($label);
                $target->($to,$loc,undef,'branch') if $branch;
                my ($kind,$n,$args)=@$a;
                if ($kind eq 'group') {
                    $walk->($n,$label,$scope,1); $depth=undef;
                } elsif ($kind eq 'out') {
                    $template->($n,$loc,$label,{},$depth);
                    ++$depth if defined $depth;
                } elsif ($kind eq 'call') {
                    if ($scope->{$n} || $scope->{'*'} && $n=~/^\$\d+$/) { $depth=undef }
                    elsif (builtin($n)) {
                        if (exists($arity{$n}) && @$args!=$arity{$n}) {
                            $error->('builtin-arity',"$n expects $arity{$n} argument(s)",$loc,$label);
                        }
                        if ($n eq 'push' && (!@$args || $args->[0][0] eq 'num' && $args->[0][1]!=@$args-1)) {
                            $error->('builtin-arity','push count mismatch',$loc,$label);
                        }
                        if ($n eq 'gotab') {
                            $error->('builtin-arity','gotab expects pairs',$loc,$label) unless @$args && @$args%2==0;
                            for (my $i=1;$i<@$args;$i+=2) {
                                $target->($args->[$i][1],$loc,undef,'state destination') if $args->[$i][0] eq 'id';
                            }
                        }
                        if ($n =~ /\A(?:goto|parse|diag)\z/ && @$args==1) {
                            my $arg=$args->[0];
                            if ($arg->[0] eq 'id') { $target->($arg->[1],$loc,$n eq 'goto' ? undef : 0,$n) }
                            elsif ($arg->[0] ne 'group') { $error->('invalid-rule-argument',"$n requires a rule or group",$loc,$label) }
                        }
                        if ($n =~ /\A(?:scopy|decimal|octal|getnam)\z/) { ++$depth if defined $depth }
                        elsif ($n eq 'emit') {
                            $error->('empty-emit','emit without translation',$loc,$label) if defined($depth) && !$depth;
                            --$depth if defined($depth) && $depth;
                        } elsif ($n =~ /\A(?:bundle|reduce|unstack|accept|goto|gotab)\z/) { $depth=undef }
                    } else {
                        if (!$scope->{$n} && !($scope->{'*'} && $n=~/^\$\d+$/) && !exists($actions->{$n}) && !exists($tokens->{$n})) {
                            $target->($n,$loc,scalar(@$args),'call');
                        }
                        $depth=undef;
                    }
                    for my $arg (@$args) {
                        if ($arg->[0] eq 'group') { $walk->($arg->[1],$label,$scope,1) }
                        elsif ($arg->[0] eq 'id' && exists $rules->{$arg->[1]}) { $edges{$label}{$arg->[1]}=1 }
                    }
                }
                $depth=undef if $branch;
            }
        }
    };
    my $walk_owner=$walk; weaken($walk);
    for my $label (sort keys %$rules) {
        my %scope=(%{$formals{$label}//{}});
        %scope=(%shared,%scope) if $jumped{$label};
        $walk->($rules->{$label},$label,\%scope,!$jumped{$label});
        # A leading unconditional, ordinary call (after a proc declaration)
        # gives a provable left-recursion edge. Other prefixes are analyzed
        # below as possible zero-progress calls rather than rejected.
        my $first=$rules->{$label}[0][0];
        $first=$rules->{$label}[0][1] if $first && $first->[0][0] eq 'call' && $first->[0][1] eq 'proc';
        if ($first && !$first->[1] && $first->[0][0] eq 'call') {
            my $n=$first->[0][1];
            $firstcall{$label}=$n if exists($rules->{$n}) && !builtin($n) && !$scope{$n} && !exists($actions->{$n});
        }
    }
    # Fixed point for possible empty successful matches. Dynamic operations
    # and branch outcomes are conservatively nullable; this is a may property.
    my %nullable=map {$_=>0} keys %$rules;
    my ($empty_rule,$empty_action);
    $empty_action=sub {
        my ($a)=@_; my ($kind,$n,$args)=@$a;
        return !length($n) if $kind eq 'lit';
        return $empty_rule->($n) if $kind eq 'group';
        return 1 unless $kind eq 'call';
        return 0 if $n=~/\A(?:any|char|fail)\z/ || exists $tokens->{$n};
        if ($n eq 'parse' || $n eq 'diag') {
            return 1 unless @$args==1;
            return $empty_rule->($args->[0][1]) if $args->[0][0] eq 'group';
            return $nullable{$args->[0][1]}//1;
        }
        return $nullable{$n} if exists($rules->{$n}) && !builtin($n) && !exists($actions->{$n});
        return 1;
    };
    $empty_rule=sub {
        for my $seq (@{$_[0]}) {
            my $empty=1;
            for my $e (@$seq) {
                # Branches can transfer on failure, even a consuming literal.
                next if $e->[1];
                unless ($empty_action->($e->[0])) { $empty=0; last }
            }
            return 1 if $empty;
        }
        return 0;
    };
    my $empty_rule_owner=$empty_rule; weaken($empty_rule);
    my $empty_action_owner=$empty_action; weaken($empty_action);
    my $changed=1;
    while ($changed) {
        $changed=0;
        for my $label (sort keys %$rules) {
            if (!$nullable{$label} && $empty_rule->($rules->{$label})) { $nullable{$label}=1; $changed=1 }
        }
    }
    my %prefix;
    my $prefix_walk;
    $prefix_walk=sub {
        my ($r,$label)=@_;
        for my $seq (@$r) {
            for my $e (@$seq) {
                my ($a,$branch)=@$e;
                if ($a->[0] eq 'group') { $prefix_walk->($a->[1],$label) }
                if ($a->[0] eq 'call') {
                    my $n=$a->[1];
                    if (!builtin($n) && exists($rules->{$n}) && !exists($actions->{$n})) { $prefix{$label}{$n}=1 }
                    if ($n eq 'parse' || $n eq 'diag') {
                        my $arg=$a->[2][0];
                        if ($arg && $arg->[0] eq 'group') { $prefix_walk->($arg->[1],$label) }
                        elsif ($arg && $arg->[0] eq 'id' && exists $rules->{$arg->[1]}) { $prefix{$label}{$arg->[1]}=1 }
                    }
                }
                last unless $branch || $empty_action->($a);
            }
        }
    };
    my $prefix_walk_owner=$prefix_walk; weaken($prefix_walk);
    $prefix_walk->($rules->{$_},$_) for sort keys %$rules;
    my %cycle;
    for my $label (sort keys %$rules) {
        my %seen; my $next=$label;
        while (defined $next && !$seen{$next}++) { $next=$firstcall{$next} }
        if (defined($next) && !$cycle{$next}++) {
            $error->('left-recursion',"left recursion via unconditional leading call to $next",$where->($next),$next);
        }
        my @queue=sort keys %{$prefix{$label}//{}}; my %visited;
        while (@queue) {
            my $n=shift @queue;
            if ($n eq $label) {
                $warn->('possible-left-recursion',"possible zero-progress recursive call to $label",$where->($label),$label);
                last;
            }
            push @queue,sort keys %{$prefix{$n}//{}} unless $visited{$n}++;
        }
    }
    my %reachable; my @queue=($entry);
    while (@queue) { my $n=shift @queue; push @queue,sort keys %{$edges{$n}//{}} unless $reachable{$n}++ }
    for my $label (sort keys %$rules) {
        $warn->('unreachable',"unreachable rule $label from $entry (may be selected as an alternate entry)",$where->($label),$label) unless $reachable{$label};
    }
    my @errors=grep {$_->{severity} eq 'error'} @diagnostics;
    my $report={entry=>$entry,diagnostics=>\@diagnostics,rule_arities=>{map {$_=>$counts{$_}} sort keys %$rules},
        nullable=>{map {$_=>0+$nullable{$_}} sort keys %nullable},
        reachable=>[sort grep {exists $rules->{$_}} keys %reachable],
        calls=>{map {$_=>[sort keys %{$edges{$_}//{}}]} sort keys %$rules},
        dynamic_parameters=>[sort keys %shared],externals=>[sort keys %{{%$actions,%$tokens}}]};
    if (@errors) {
        die bless {report=>$report,text=>join('',map {"grammar $_->{location}: $_->{message} [$_->{code}]\n"} @errors)},'TMG::LinkFailure';
    }
    return $report;
}

sub analysis { return dclone($_[0]{analysis}) }

sub action {
    my ($kind,$n,$args,$locals)=@{$_[0]};
    if ($kind eq 'lit') {
        advance(); charge_scan(length($n));
        return miss("<$n>") unless substr($vm->{input},$vm->{pos},length $n) eq $n;
        $vm->{pos}+=length $n; return 1;
    }
    return deliver(['alias',$n,{%{$frame->{aliases}}}]) if $kind eq 'out';
    if ($kind eq 'calc') { my $v=calc($n); return !$args || $v }
    my $target=$kind eq 'group' || $kind eq 'group_ir' ? $_[0] : resolve(['id',$n]);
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
        append_bounded(\$vm->{word},$a[0][1],'word'); return 1;
    }
    if ($n eq 'smark') { advance(); $vm->{word}=''; return 1 }
    if ($n eq 'scopy') { return deliver(['text',$vm->{word}]) }
    if ($n eq 'size') { $vm->{vars}{variable($a[0])}=length $vm->{word}; return 1 }
    if ($n eq 'eof') { advance(); return !length(peek()) || miss('end of input') }
    if ($n eq 'char') {
        return miss('character') unless length(peek());
        charge_scan(1); $vm->{vars}{variable($a[0])}=ord(peek()); ++$vm->{pos}; return 1;
    }
    if ($n eq 'any' || $n eq 'string') {
        my $set=value($a[0]);
        while (1) {
            advance();
            last unless matches($set,peek());
            charge_scan(1); append_bounded(\$vm->{word},peek(),'word'); ++$vm->{pos};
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
        append_report('output',render($list->[-1],$list,$#$list,[],{}));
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
        die "invalid action reply by $n\n" unless ref($reply) eq 'HASH';
        for my $field (qw(word text)) {
            die "invalid $field by $n\n" if exists($reply->{$field}) && (!defined($reply->{$field}) || ref($reply->{$field}));
        }
        if (exists $reply->{diagnostics}) {
            die "invalid diagnostics by $n\n" unless ref($reply->{diagnostics}) eq 'ARRAY' &&
                !grep { !defined($_) || ref($_) } @{$reply->{diagnostics}};
        }
        my $len=$reply->{consume}//0;
        die "invalid consumption by $n\n" unless !ref($len) && $len =~ /^\d+\z/ && $len<=length($vm->{input})-$vm->{pos};
        charge_scan($len);
        $vm->{pos}+=$len;
        append_report('diagnostic',/\n\z/ ? $_ : "$_\n") for @{$reply->{diagnostics}//[]};
        if (exists $reply->{word}) { check_word($reply->{word}); $vm->{word}=$reply->{word} }
        die "TMG output limit exceeded\n" if defined($reply->{text}) && length($reply->{text})>$vm->{limits}{output};
        return deliver(['text',$reply->{text}]) if defined $reply->{text};
        return 1;
    }
    my $print=$n eq 'parse' || $n eq 'diag';
    my ($ok,$result)=$print ? invoke($a[0],[]) : invoke($target,\@a);
    return $ok unless $ok && $result;
    if ($print) {
        append_report($n eq 'diag'?'diagnostic':'output',render($result,[],0,[],{}));
        return 1;
    }
    return deliver($result);
}

# TMG-IR/1 is an executable control-flow program. A block has a flat vector
# of action instructions and an explicit success and failure edge per action.
# Returning false is the only implicit cursor rollback at a frame boundary.
# Branch jumps resolve through the current dynamic parameters, while numeric
# PC edges stay inside a block. All effectful action primitives are shared
# with the classic tree evaluator.
sub lower_action;
sub lower_block {
    my ($rule)=@_;
    my @code;
    my @starts;
    my @pending;
    my $declaration;
    for my $ci (0..$#$rule) {
        push @starts,scalar @code;
        my $seq=$rule->[$ci];
        my $begin=0;
        if ($ci==0 && @$seq && $seq->[0][0][0] eq 'call' && $seq->[0][0][1] eq 'proc') {
            # PROC does not commit the first alternative and has no tick.
            $declaration=lower_action($seq->[0][0]);
            $begin=1;
        }
        for my $i ($begin..$#$seq) {
            my ($action,$branch,$target,$alias,$span)=@{$seq->[$i]};
            my $pc=scalar @code;
            my $inst={op=>'action',action=>lower_action($action),alias=>$alias,span=>$span,
                success=>['pc',$pc+1],failure=>['return',0]};
            if ($branch) {
                $inst->{branch}=1;
                $inst->{$branch eq '\\' ? 'success':'failure'}=['jump',$target];
                $inst->{$branch eq '\\' ? 'failure':'success'}=['pc',$pc+1];
            } elsif ($i==$begin) {
                push @pending,[$pc,$ci+1];
            }
            push @code,$inst;
        }
        push @code,{op=>'return',ok=>1};
    }
    push @starts,scalar @code;
    push @code,{op=>'return',ok=>0};
    for my $fix (@pending) { $code[$fix->[0]]{failure}=['pc',$starts[$fix->[1]]] }
    return {entry=>0,code=>\@code,declaration=>$declaration};
}
sub lower_action {
    my ($a)=@_;
    if ($a->[0] eq 'group') { return ['group_ir',lower_block($a->[1])] }
    if ($a->[0] eq 'call') { return ['call',$a->[1],[map {lower_action($_)} @{$a->[2]}],dclone($a->[3])] }
    return dclone($a);
}
sub lower_ir {
    my ($self)=@_;
    return {format=>'TMG-IR/1',entry=>$self->{analysis}{entry}//$self->{start},
        rules=>{map {$_=>lower_block($self->{rules}{$_})} sort keys %{$self->{rules}}},
        templates=>dclone($self->{templates}),data=>dclone($self->{data}),
        dynamic_parameters=>dclone($self->{analysis}{dynamic_parameters}),
        externals=>dclone($self->{analysis}{externals})};
}
sub ir { return dclone($_[0]{ir}) }

# Validate structure, explicit edges, finite forward local CFG, action and
# translation instruction variants. Source linking validates names and
# static arities; dynamic bindings remain checked by the VM when called.
# This verifier is for the compiler's representation, not an untrusted
# bytecode loader. No external IR execution entry point is implied.
sub verify_ir {
    my ($self,$ir)=@_; $ir//=$self->{ir};
    my $bad=sub {die "invalid TMG IR: $_[0]\n"};
    my $array=sub {ref($_[0]) eq 'ARRAY'};
    my $hash=sub {ref($_[0]) eq 'HASH'};
    my $scalar=sub {defined($_[0]) && !ref($_[0])};
    my $number=sub {$scalar->($_[0]) && $_[0]=~/\A[0-9]+\z/};
    my $ident=sub {$scalar->($_[0]) && $_[0]=~/\A(?:[a-zA-Z_]\w*|\$\d+)\z/};
    $bad->('malformed module') unless $hash->($ir) && ($ir->{format}//'') eq 'TMG-IR/1' &&
        $hash->($ir->{rules}) && $hash->($ir->{templates}) && $hash->($ir->{data}) &&
        $array->($ir->{dynamic_parameters}) && $array->($ir->{externals}) &&
        $ident->($ir->{entry}) && exists $ir->{rules}{$ir->{entry}};
    $bad->('invalid external name') if grep {!$ident->($_)} @{$ir->{externals}};
    $bad->('invalid dynamic parameter') if grep {$_ ne '*' && !$ident->($_)} @{$ir->{dynamic_parameters}};
    my %dynamic=map {$_=>1} @{$ir->{dynamic_parameters}};
    my %external=map {$_=>1} @{$ir->{externals}};
    my $dynamic=sub {$dynamic{$_[0]} || $dynamic{'*'} && $_[0]=~/^\$\d+$/};
    my $target=sub { $ident->($_[0]) && (exists($ir->{rules}{$_[0]}) || $dynamic->($_[0])) };
    my ($check_block,$check_action,$check_template,$check_expression);
    $check_expression=sub {
        my ($a)=@_;
        $bad->('malformed arithmetic instruction') unless $array->($a) && $scalar->($a->[0]);
        my ($tag,$x,$y,$z)=@$a;
        if ($tag eq 'num') { $bad->('invalid numeric constant') unless @$a==2 && $scalar->($x) && $x=~/\A\d+(?:\.\d+)?(?:e[+\-]?\d+)?\z/i }
        elsif ($tag eq 'var') { $bad->('invalid variable') unless @$a==2 && $ident->($x) }
        elsif ($tag eq 'pre' || $tag eq 'post') {
            $bad->('invalid unary operation') unless @$a==3 && $scalar->($x) && $x=~/\A(?:\+\+|--|[-!~+])\z/;
            $check_expression->($y);
        } elsif ($tag eq 'op' || $tag eq 'assign') {
            $bad->('invalid binary operation') unless @$a==4 && $scalar->($x) &&
                ($tag eq 'op' ? exists($ops{$x}) : $x eq '=' || substr($x,0,1) eq '=' && exists($ops{substr($x,1)}));
            $check_expression->($y);$check_expression->($z);
        } elsif ($tag eq 'cond') {
            $bad->('invalid conditional expression') unless @$a==4;
            $check_expression->($_) for ($x,$y,$z);
        } else { $bad->("unknown expression opcode $tag") }
    };
    $check_template=sub {
        my ($t)=@_;
        $bad->('malformed template instruction') unless $array->($t) && $scalar->($t->[0]);
        if ($t->[0] eq 'named') {
            $bad->('unknown named template') unless @$t==2 && $ident->($t->[1]) && exists $ir->{templates}{$t->[1]};
        } elsif ($t->[0] eq 'body') {
            $bad->('invalid template body') unless @$t==3 && $array->($t->[1]) && $array->($t->[2]) &&
                !grep {!$ident->($_)} @{$t->[1]};
            for my $part (@{$t->[2]}) {
                $bad->('malformed translation instruction') unless $array->($part) && $scalar->($part->[0]);
                if ($part->[0] eq 'text') {
                    $bad->('invalid text') unless @$part==2 && $scalar->($part->[1]);
                } elsif ($part->[0] eq 'ref') {
                    $bad->('invalid translation reference') unless @$part==4 &&
                        ($ident->($part->[1]) || $number->($part->[1])) &&
                        $array->($part->[2]) && $array->($part->[3]) &&
                        !grep {!$number->($_)} @{$part->[2]};
                    $check_template->($_) for @{$part->[3]};
                } else {$bad->('unknown translation instruction')}
            }
        } else {$bad->('unknown template instruction')}
    };
    $check_action=sub {
        my ($a,$argument)=@_;
        $bad->('malformed action') unless $array->($a) && $scalar->($a->[0]);
        my ($tag,$n,$args,$locals)=@$a;
        if ($tag eq 'group_ir') { $bad->('invalid group') unless @$a==2; $check_block->($n) }
        elsif ($tag eq 'call') {
            $bad->('malformed call') unless !$argument && @$a==4 && $ident->($n) && $array->($args) &&
                $array->($locals) && !grep {!$ident->($_)} @$locals;
            $bad->('unknown call target') unless builtin($n) || exists($ir->{rules}{$n}) || $dynamic->($n) || $external{$n};
            $bad->('invalid builtin arity') if !$dynamic->($n) && exists($arity{$n}) && @$args!=$arity{$n};
            if (!$dynamic->($n) && $n=~/\A(?:goto|parse|diag)\z/) {
                $bad->('unknown rule argument') unless @$args==1 && ($args->[0][0] eq 'group_ir' || $args->[0][0] eq 'id' && $target->($args->[0][1]));
            }
            $check_action->($_,1) for @$args;
        } elsif ($tag eq 'lit') {
            $bad->('invalid literal') unless @$a==2 && $scalar->($n);
        } elsif ($tag eq 'out') {
            $bad->('invalid delivery') unless !$argument && @$a==2; $check_template->($n);
        } elsif ($tag eq 'calc') {
            $bad->('invalid calculation') unless !$argument && @$a==3 && (!defined($args) || $args eq '?');
            $check_expression->($n);
        } elsif ($tag eq 'num') {
            $bad->('invalid numeric argument') unless $argument && @$a==2 && $number->($n);
        } elsif ($tag eq 'id') {
            $bad->('invalid identifier argument') unless $argument && @$a==2 && $ident->($n);
        } elsif ($tag eq 'set') {
            $bad->('invalid character class') unless $argument && @$a==3 && $hash->($n);
        } else {$bad->("unknown action opcode $tag")}
    };
    $check_block=sub {
        my ($b)=@_;
        $bad->('malformed block') unless $hash->($b) && $number->($b->{entry}) && $b->{entry}==0 &&
            $array->($b->{code}) && @{$b->{code}};
        if (defined $b->{declaration}) {
            $check_action->($b->{declaration},0);
            $bad->('invalid declaration') unless $b->{declaration}[0] eq 'call' && $b->{declaration}[1] eq 'proc';
        }
        my $count=@{$b->{code}};
        for my $pc (0..$count-1) {
            my $inst=$b->{code}[$pc];
            $bad->('malformed instruction') unless $hash->($inst) && $scalar->($inst->{op});
            if ($inst->{op} eq 'return') {
                $bad->('invalid return') unless $number->($inst->{ok}) && $inst->{ok}<=1;
                next;
            }
            $bad->('unknown instruction') unless $inst->{op} eq 'action';
            $check_action->($inst->{action},0);
            $bad->('invalid alias') if defined($inst->{alias}) && !$ident->($inst->{alias});
            for my $edge ($inst->{success},$inst->{failure}) {
                $bad->('malformed edge') unless $array->($edge) && @$edge==2 && $scalar->($edge->[0]);
                if ($edge->[0] eq 'pc') {
                    $bad->('out-of-range or backward PC edge') unless $number->($edge->[1]) && $edge->[1]>$pc && $edge->[1]<$count;
                } elsif ($edge->[0] eq 'return') {
                    $bad->('invalid return edge') unless $number->($edge->[1]) && $edge->[1]<=1;
                } elsif ($edge->[0] eq 'jump') {
                    $bad->('invalid jump target') unless $target->($edge->[1]);
                    $bad->('jump without branch') unless $inst->{branch};
                } else {$bad->('unknown edge')}
            }
        }
        $bad->('block lacks return terminator') unless $b->{code}[-1]{op} eq 'return';
    };
    my $check_block_owner=$check_block; weaken($check_block);
    my $check_action_owner=$check_action; weaken($check_action);
    my $check_template_owner=$check_template; weaken($check_template);
    my $check_expression_owner=$check_expression; weaken($check_expression);
    $check_block->($_) for values %{$ir->{rules}};
    $check_template->($_) for values %{$ir->{templates}};
    $check_action->($_,1) for values %{$ir->{data}};
    return 1;
}

sub execute_ir {
    my ($target)=@_;
    RULE: while (1) {
        $frame->{label}=$target->[0] eq 'id' ? $target->[1] : '(group)';
        my $block=$target->[0] eq 'group_ir' ? $target->[1] :
            $program->{ir}{rules}{$target->[1]}//die "undefined rule $target->[1]\n";
        print STDERR "at $vm->{pos}  ",$frame->{label},"\n" if $vm->{trace};
        action($block->{declaration}) if $block->{declaration};
        my $pc=$block->{entry};
        while (1) {
            my $inst=$block->{code}[$pc];
            return $inst->{ok} if $inst->{op} eq 'return';
            tick();
            my $start=$vm->{pos};
            my $ok=action($inst->{action});
            $vm->{pos}=$start unless $ok;
            $frame->{aliases}{$inst->{alias}}=$#{$frame->{list}} if defined($inst->{alias}) && $ok;
            my $edge=$inst->{$ok?'success':'failure'};
            if ($edge->[0] eq 'jump') {
                $target=resolve(['id',$edge->[1]]); next RULE;
            }
            if ($frame->{jump}) { $target=delete $frame->{jump}; next RULE }
            return $edge->[1] if $edge->[0] eq 'return';
            $pc=$edge->[1];
        }
    }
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
    my $env=($target->[0] eq 'group' || $target->[0] eq 'group_ir') ? ($target->[2]//{%{$frame->{env}}}) : {};
    local $frame={stack=>[],list=>[],args=>$args,env=>$env,saved=>{},aliases=>{}};
    my $ok=$vm->{engine} eq 'reference' ? execute($target) : execute_ir($target);
    $vm->{vars}{$_}=$frame->{saved}{$_} for keys %{$frame->{saved}};
    $vm->{pos}=$start unless $ok;
    return ($ok,$ok && @{$frame->{list}} ? ['bundle',$frame->{list}] : undef);
}
sub run {
    my ($self,$input,%opt)=@_;
    my $engine=$opt{engine}//'ir';
    die "unknown TMG engine $engine\n" unless $engine eq 'ir' || $engine eq 'reference';
    die "undefined rule ".($opt{start}//$self->{start})."\n" unless exists $self->{rules}{$opt{start}//$self->{start}};
    die "invalid TMG input\n" unless defined($input) && !ref($input);
    my %limits;
    my %defaults=(input=>64*1024*1024, output=>64*1024*1024, word=>16*1024*1024,
        scan=>128*1024*1024, deliveries=>1_000_000);
    for my $name (keys %defaults) {
        my $n=$opt{"max_$name"}//$defaults{$name};
        die "invalid TMG max_$name\n" unless !ref($n) && $n=~/\A[0-9]+\z/ && $n<=9_007_199_254_740_991;
        $limits{$name}=0+$n;
    }
    die "TMG input limit exceeded\n" if length($input)>$limits{input};
    my $steps=$opt{steps}//1_000_000;
    die "invalid TMG steps\n" unless !ref($steps) && $steps=~/\A[0-9]+\z/ && $steps<=9_007_199_254_740_991;
    local $program=$self;
    local $ignore;
    local $vm={actions=>$opt{actions}//{},state=>{},input=>$input,pos=>0,far=>0,expected=>{},word=>'',vars=>{},
              output=>'',diagnostic=>'',depth=>0,level=>0,
              steps=>$steps,trace=>$opt{trace},engine=>$engine,limits=>\%limits,scan=>$limits{scan},deliveries=>$limits{deliveries}};
    for my $k (keys %{$self->{data}}) { $vm->{vars}{$k}=value($self->{data}{$k}) }
    my ($ok,$result)=invoke(['id',$opt{start}//$self->{start}],[]);
    $ok=miss('end of input') if $ok && $opt{full} && $vm->{pos}<length $input;
    if ($ok && $result && $opt{render}) { append_report('output',render($result,[],0,[],{})) }
    my $error='input '.loc($input,$vm->{far}).': expected '.
        (join(' or ',sort keys %{$vm->{expected}}) || 'successful rule');
    return {ok=>!!$ok,output=>$vm->{output},diagnostic=>$vm->{diagnostic},
            consumed=>$vm->{pos},error=>$ok ? undef : $error};
}
package TMG::LinkFailure;
use overload '""'=>sub {$_[0]{text}},fallback=>1;
sub report { return Storable::dclone($_[0]{report}) }
package TMG;

1;
