use strict;
use warnings;
use Config;
use File::Temp qw(tempdir);
use Test::More;
use NeoTMG;
use JSON::PP;
my $sdk=NeoTMG->new;
my $bridge=$ENV{NEOTMG_MLVM}//"$sdk->{root}/build/neo-mlvm";
plan skip_all=>'MLVM bridge unavailable (make mlvm)' unless -x $bridge;
sub run { $sdk->pipeline({kind=>'mlvm',data=>$_[0]},['mlvm-run'])->{data} }
sub fails {
    my ($fn,$re,$title)=@_;
    my $ok=eval {$fn->(); 1};
    ok(!$ok && $@=~$re,$title) or diag($@);
}
my $module=NeoTMG::read_file('examples/dialects/calc.mlvm');
my $schema=decode_json(NeoTMG::read_file('examples/dialects/calc.json'));
is_deeply($sdk->dialects,[qw(arith func neoint)],'built-in registry');
fails(sub{run($module)},qr/failed/,'unregistered dialect rejected by MLVM parser');
$sdk->register_dialect($schema);
is_deeply($sdk->dialects,[qw(arith calc func neoint)],'custom dialect registered');
my $catalog=decode_json($sdk->pipeline({kind=>'bytes',data=>''},['mlvm-schema'])->{data});
is($catalog->{format},'NeoTMG/MLVM-dialects/1','real registry introspection format');
my ($calc_schema)=grep {$_->{namespace} eq 'calc'} @{$catalog->{dialects}};
is($calc_schema->{operations}[1]{lower_to},'arith.fmul','custom operation reflected from MLVM registry');
is(run($module),"42\n",'alias lowered through MLVM and executed by MuLL');
my $verified=$sdk->pipeline({kind=>'text',data=>$module},['mlvm-verify']);
like($verified->{data},qr/calc\.times.*f64, f64.*f64/,'MLVM verified and populated signatures');
my $lower=$sdk->pipeline($verified,['mlvm-lower']);
like($lower->{data},qr/arith\.fmul/,'checked alias lowering');
is(run($lower->{data}),"42\n",'lowered module executable');
like($sdk->pipeline($verified,['mlvm-mull'])->{data},qr/return _mlvm/,'real scalar lowering to MuLL');
like($sdk->pipeline($verified,['mlvm-graph'])->{data},qr/\S/,'real MLVM MuLL graph');
like($sdk->pipeline($verified,['mlvm-mu3ac'])->{data},qr/\(mu3ac 1/,'real MLVM Mu3AC backend');
my $floatasm=$sdk->pipeline($verified,['mlvm-assembly']);
like($floatasm->{data},qr/mu3ac_entry/,'MLVM native assembly');
my $calc=$sdk->translate(NeoTMG::read_file('examples/dialects/calc.t'),'6x7',full=>1);
is($sdk->pipeline($calc,['mlvm','mlvm-run'])->{data},"42\n",'TMG source directly generates custom MLVM dialect');
my $cli=NeoTMG::command('6x7',$^X,'bin/neotmg','translate','examples/dialects/calc.t',
    '--dialect','examples/dialects/calc.json','--full','--pass','mlvm','--pass','mlvm-run');
is($cli,"42\n",'CLI dialect grammar execution');
if (-x ($ENV{NEOTMG_CCAMR}//'bin/neo-ccamr')) {
    is(NeoTMG::command('6x7',$^X,'bin/neotmg','translate','examples/dialects/calc.t',
        '--dialect-script','ccamr:examples/dialects/calc.lua','--full','--pass','mlvm','--pass','mlvm-run'),
        "42\n",'CCAMR dialect authoring');
} else {
    SKIP: {skip 'CCAMR bridge unavailable',1}
}
my $independent=NeoTMG->new;
fails(sub{$independent->pipeline($verified,['mlvm-run'])},qr/failed/,'dialects are context-owned');
fails(sub{$sdk->register_dialect($schema)},qr/duplicate/,'duplicate registration rejected');
my $bad=NeoTMG->new;
$bad->register_dialect({namespace=>'bad',operations=>[
    {name=>'bad.op',operands=>['i64','i64'],results=>['i64'],effects=>['pure'],lower_to=>'arith.fmul'}
]});
fails(sub{$bad->pipeline({kind=>'text',data=>'module {}'},['mlvm-verify'])},qr/failed/,'signature-changing lowering rejected');
$bad=NeoTMG->new;
$bad->register_dialect({namespace=>'bad',operations=>[
    {name=>'bad.op',operands=>['f64','f64'],results=>['f64'],effects=>['pure'],lower_to=>'arith.fmul'}
]});
fails(sub{$bad->pipeline({kind=>'text',data=>'module {}'},['mlvm-verify'])},qr/failed/,'effect-erasing lowering rejected');
$bad=NeoTMG->new;
$bad->register_dialect({namespace=>'bad',operations=>[
    {name=>'bad.a',operands=>[],results=>[],effects=>['pure'],lower_to=>'bad.b'},
    {name=>'bad.b',operands=>[],results=>[],effects=>['pure'],lower_to=>'bad.a'}
]});
fails(sub{$bad->pipeline({kind=>'text',data=>'module {}'},['mlvm-verify'])},qr/failed/,'cyclic lowering rejected');
for my $text (
    'module { %a = neoint.constant() [9223372036854775808]; neoint.return(%a); }',
    'module { %a = neoint.constant() [1]; %a = neoint.constant() [2]; neoint.return(%a); }',
    'module { neoint.return(%missing); }',
    'module { %a = arith.constant() [1]; neoint.return(%a); }',
    'module { %a = arith.constant() [true]; func.return(%a); }',
    'module { %a = neoint.constant() [1]; neoint.return(%a); neoint.return(%a); }'
) { fails(sub{$sdk->pipeline({kind=>'mlvm',data=>$text},['mlvm-verify'])},qr/failed/,'invalid MLVM rejected') }
is(run('module { %a = neoint.constant() [9223372036854775807]; %b = neoint.constant() [1]; %c = neoint.add(%a,%b); neoint.return(%c); }'),"-9223372036854775808\n",'i64 wrapping');
is(run('module { %a = neoint.constant() [-7]; %b = neoint.constant() [2]; %c = neoint.sdiv(%a,%b); neoint.return(%c); }'),"-3\n",'integer signed division');
fails(sub{run('module { %a = neoint.constant() [1]; %b = neoint.constant() [0]; %c = neoint.sdiv(%a,%b); neoint.return(%a); }')},qr/failed/,'eager dead trapping division');
is(run('module { %a = arith.constant() [2.5]; %b = arith.constant() [4]; %c = arith.fmul(%a,%b); func.return(%c); }'),"10\n",'finite f64 execution');
fails(sub{run('module { %a = arith.constant() [1]; %b = arith.constant() [0]; %c = arith.fdiv(%a,%b); func.return(%a); }')},qr/failed/,'floating unused trap still observable');
is(run('module { %a = arith.constant_bool() [true]; func.return_bool(%a); }'),"true\n",'bool execution');
$sdk->load('examples/extensions/Tools.pl');
my $artifact=$sdk->translate(NeoTMG::read_file('examples/postfix.t'),'2+3*4',full=>1);
my $ssa=$sdk->pipeline($artifact,['postfix-ir']);
my $result=$sdk->pipeline($ssa,['mlvm','mlvm-run']);
is($result->{data},"14\n",'postfix -> SSA -> MLVM -> interpreter');
my $reexport=$sdk->pipeline($ssa,['mlvm','mlvm-ssa-export']);
is_deeply(decode_json($reexport->{data}),decode_json($ssa->{data}),'integer MLVM export preserves SSA');
my $typed=$sdk->pipeline($sdk->typed_artifact($artifact),['postfix-ir','mlvm','mlvm-run']);
is($typed->{data},"14\n",'typed pipeline integration');
is(scalar @{$typed->{provenance}},4,'typed artifact history');
$sdk->register(dialect_lowering=>'identity'=>sub{$_[0]});
is($sdk->pipeline($verified,['mlvm-lower-with:identity','mlvm-run'])->{data},"42\n",'SDK procedural lowering verified');
$sdk->register(dialect_lowering=>'invalid'=>sub{{kind=>'mlvm',data=>'module { nope.missing(); }'}});
fails(sub{$sdk->pipeline($verified,['mlvm-lower-with:invalid'])},qr/failed/,'custom lowered output independently verified');

SKIP: {
    skip 'Linux x86_64 native toolchain unavailable',2 unless $^O eq 'linux'&&$Config{archname}=~/\Ax86_64/&&-x 'build/neo-codegen';
    my $dir=tempdir(CLEANUP=>1);
    my $obj="$dir/int.o";
    $sdk->pipeline($ssa,['mlvm','mlvm-ssa-export','native'],"file:$obj");
    my $cc=$ENV{NEOTMG_CC}//'cc';
    my $c='#include <stdint.h>'."\n".'extern int64_t neotmg_entry(void); int main(void){return neotmg_entry()!=14;}'."\n";
    NeoTMG::command($c,$cc,'-x','c','-','-x','none',$obj,'-o',"$dir/int");
    is(NeoTMG::command('',"$dir/int"),'','real MLVM integer object linked and executed');
    my $libdsl=$ENV{NEOTMG_LIBDSL}//'../../firestone/libdsl';
    my $asm="$dir/float.s";
    $sdk->pipeline($verified,['mlvm-assembly'],"file:$asm");
    NeoTMG::command('',$ENV{CXX}//'c++','-std=c++20','-O1','-pthread',"-I$libdsl",
        $asm,"$libdsl/mull/mu3ac/Runtime.cpp","$libdsl/mull/mu3ac/Main.cpp",'-o',"$dir/float");
    is(NeoTMG::command('',"$dir/float"),"42\n",'real MLVM MuLL native executable');
}
done_testing;
