use strict;
use warnings;
use Test::More;
use TMG;
use NeoTMG;
use NeoTMG::Grammar;
use JSON::PP;
use Scalar::Util qw(weaken);

sub rejects {
    my ($fn,$re,$title)=@_;
    eval {$fn->()};
    like($@,$re,$title);
}
rejects(sub {TMG->new("main:\n  missing;")},qr/grammar 2:3: undefined rule missing/,'undefined rule with source span');
rejects(sub {TMG->new('main: helper; helper: proc(x) x;')},qr/rule helper expects 1 argument/,'rule arity');
rejects(sub {TMG->new('main: any;')},qr/any expects 1 argument/,'builtin arity');
rejects(sub {TMG->new('main: <a>/missing;')},qr/undefined rule missing.*branch/,'branch linking');
rejects(sub {TMG->new('main: stack gotab(main,missing);')},qr/undefined rule missing.*state destination/,'state table linking');
rejects(sub {TMG->new('main: = unknown;')},qr/unknown translation unknown/,'named template linking');
rejects(sub {TMG->new('main: = { 2 };')},qr/invalid translation reference 2/,'invalid delivery index');
rejects(sub {TMG->new('main: emit;')},qr/emit without translation/,'empty emit');
rejects(sub {TMG->new('main: main | <x>;')},qr/left recursion/,'direct left recursion');
rejects(sub {TMG->new('main: helper; helper: main;')},qr/left recursion/,'mutual left recursion');
my $warn=TMG->new('main: (<a> <b>) | <a> <c>; dead: succ;');
ok(grep({$_->{code} eq 'unreachable'} @{$warn->analysis->{diagnostics}}),'unreachable rule warning');
is_deeply($warn->analysis->{reachable},['main'],'reachable labels');
my $overlap=TMG->new('main: <a> <b> | <a> <c>;');
ok(grep({$_->{code} eq 'commit-prefix'} @{$overlap->analysis->{diagnostics}}),'commitment warning');
rejects(sub {TMG->new('main: <a> | <a>;',strict_grammar=>1)},qr/commit-prefix/,'strict analysis promotes warnings');
my $nullable=TMG->new('main: empty; empty: succession; succession: succ; consuming: <x>;');
is_deeply($nullable->analysis->{nullable},{main=>1,empty=>1,succession=>1,consuming=>0},'nullability fixed point');
my $dynamic=TMG->new('main: <x> call((<y>)); call: proc(action) action;');
ok($dynamic->run('xy',full=>1)->{ok},'parameterized rule closes over caller');
my $late=TMG->new('main: word((<b>)); word: <a> params(1) $1;');
ok($late->run('ab',full=>1)->{ok},'late dynamic positional declaration');
my $shared=TMG->new('main: invoke((<a>)); invoke: proc(p) goto(jump); jump: p;');
ok($shared->run('a',full=>1)->{ok},'goto retains dynamic frame');
my $sdk=NeoTMG->new;
rejects(sub {$sdk->compile("%start no_such\nm: <a>;")},qr/undefined rule no_such/,'unknown explicit entry');
rejects(sub {$sdk->compile("%token eof /x/\nm: eof;")},qr/grammar 1:1: token conflicts with built-in action eof/,'built-in token conflict');
rejects(sub {$sdk->compile("%token X /x*/\nm: X;")},qr/empty token X/,'zero-width token rejected');
rejects(sub {$sdk->compile("%token X /x/\nX: <a>;")},qr/token conflicts with rule X/,'rule/token collision');
rejects(sub {$sdk->compile("%skip /\\s*/\n%token X /x/\nm:\n  X missing;")},qr/grammar 4:5: undefined rule missing/,'directives preserve offsets');
my $start=$sdk->compile("%start b\na: <a>; b: <b>;");
is($start->analysis->{entry},'b','selected entry analyzed');
ok(eval {$start->run('b',full=>1);1},'selected entry executed');

# Verify flat control flow, explicit branch destinations, nested groups and
# immutable snapshots. Run both engines from the same input and compare
# effects, diagnostics, failures and consumed counts.
my $ir=$shared->ir;
is($ir->{format},'TMG-IR/1','IR schema');
ok($shared->verify_ir($ir),'compiler output verifies');
ok(eval {JSON::PP->new->canonical->encode($ir)},'IR is serializable');
my ($group)=grep {$_->[0] eq 'group_ir'} @{$ir->{rules}{main}{code}[0]{action}[2]};
ok($group && @{$group->[1]{code}},'argument is lowered into executable group block');
$ir->{rules}{main}{code}[0]{success}=['pc',99999];
rejects(sub {$shared->verify_ir($ir)},qr/out-of-range/, 'verifier detects tampered PC');
ok($shared->verify_ir,'IR snapshot cannot corrupt compiler');
my $branched=TMG->new('main: <x>/alternative; alternative: <y>;');
my $bi=$branched->ir;
$bi->{rules}{main}{code}[0]{failure}=['jump','not_found'];
rejects(sub {$branched->verify_ir($bi)},qr/invalid jump target/,'verifier detects unlinked jump');
$bi=$branched->ir;
$bi->{rules}{main}{code}[0]{action}[0]='bogus';
rejects(sub {$branched->verify_ir($bi)},qr/unknown action opcode/,'verifier detects unknown opcode');

my @cases=(
    ['postfix',qw(1 1+2*3 (1+2)*3 1+ 1+x 3-2-1)],
    ['symbols','one two one','one','x y z',''],
    ['list','a,b','a,','a,bc, def','', 'z'],
    ['equal',map {('a'x$_).('b'x$_).('c'x$_)} 0..8],
);
for my $case (@cases) {
    my ($file,@inputs)=@$case;
    my $g=TMG->new(NeoTMG::read_file("examples/$file.t"));
    push @inputs,'!!','aabbbcc';
    for my $input (@inputs) {
        is_deeply($g->run($input,engine=>'ir'),$g->run($input,engine=>'reference'),"differential $file '$input'");
    }
}
my $side_effect=TMG->new('main: a | decimal(x); a: [x++] fail; x: 0;');
is_deeply($side_effect->run('',render=>1),$side_effect->run('',engine=>'reference',render=>1),'failed branch preserves side effects');
my $b=TMG->new('main: <a>\\yes <b>; yes: = {<yes>};');
for ('a','b','c') { is_deeply($b->run($_,full=>1,render=>1),$b->run($_,engine=>'reference',full=>1,render=>1),'branch result differential') }

# Bounded scan, delivery, input, and render budgets affect both engines.
for my $engine (qw(ir reference)) {
    rejects(sub {TMG->new('m: <abcd>;')->run('abcd',max_input=>3,engine=>$engine)},qr/input limit/,"$engine input bound");
    rejects(sub {TMG->new('m: string(<<a>>);')->run('aaaa',max_scan=>3,engine=>$engine)},qr/scan limit/,"$engine scan bound");
    rejects(sub {TMG->new('m: string(<<a>>);')->run('aaaa',max_word=>3,engine=>$engine)},qr/word limit/,"$engine word bound");
    rejects(sub {TMG->new('m: = {<a>} = {<b>};')->run('',max_deliveries=>1,engine=>$engine)},qr/delivery limit/,"$engine delivery bound");
    rejects(sub {TMG->new('m: = {<a>} = {1 1 1 1};')->run('',render=>1,max_output=>3,engine=>$engine)},qr/output limit/,"$engine output bound");
    rejects(sub {TMG->new('m: goto(m);')->run('',steps=>3,engine=>$engine)},qr/step limit/,"$engine step bound");
}
$sdk->register(action=>structured=>sub{{text=>'ok',diagnostics=>['one','two']}});
my $a=$sdk->compile('main: structured;')->run('',render=>1);
is($a->{data},'ok','structured action translation');
is($a->{diagnostic},"one\ntwo\n",'structured diagnostics');
$sdk->register(action=>bad_reply=>sub{'bad'});
rejects(sub {$sdk->compile('m: bad_reply;')->run('')},qr/invalid action reply/,'malformed extension reply');
$sdk->register(action=>overspend=>sub{{consume=>999}});
rejects(sub {$sdk->compile('m: overspend;')->run('x')},qr/invalid consumption/,'invalid extension cursor advance');

# Recursive linker closures must not keep an SDK callback alive.
{
    my $obj=bless {},'Test::GrammarLifetime';
    my $weak=$obj; weaken($weak);
    my $sdk=NeoTMG->new;
    $sdk->register(action=>lifetime=>do {my $hold=$obj; sub {{text=>ref($hold)}}});
    $obj=undef;
    my $g=$sdk->compile('main: lifetime;');
    $sdk=undef; ok(defined($weak),'compiled parser retains action snapshot');
    $g=undef; ok(!defined($weak),'linker does not retain callback cycle');
}
done_testing;
