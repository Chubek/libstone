use strict;
use warnings;
use Test::More;
use NeoTMG;
use NeoTMG::IDL;
use File::Temp qw(tempdir);
use JSON::PP;
my $sdk=NeoTMG->new->load('plugins/IDLGen/IDLGen.pl')->load('examples/extensions/Tools.pl');
my $src=NeoTMG::read_file('examples/math.neo');
sub generate {
    my ($target,$data,%o)=@_;
    return $sdk->call(generator=>'idlgen',$data,{target=>$target,%o});
}
sub fails {
    my ($fn,$re,$title)=@_;
    eval { $fn->() };
    like($@,$re,$title);
}
my $grammar=$sdk->compile(NeoTMG::read_file('examples/assign.nt'));
for my $n (0,15,234) {
    is($grammar->run("x = $n\n")->{data},"store $n, \@x\n","typed token $n");
}
fails(sub { $grammar->run("x = bad") },qr/NUMBER/,'token failure');
fails(sub { $sdk->compile("%token X /x*/\nm: X;")->run('') },qr/empty token/,'empty token guard');
is($sdk->translate('m: hexword;','0x2a',render=>1)->{data},42,'plugin action');
is($sdk->translate('m: hexword | <hi> = { <ok> };','hi',render=>1)->{data},'ok','rejected action');
fails(sub { $sdk->register(action=>hexword=>sub{}) },qr/duplicate/,'plugin conflict');
my %needle=(typescript=>qr/factorial\(n: bigint\): bigint/,webidl=>qr/required long x;/,wit=>qr/x: s32,/,proto3=>qr/int32 x = 1;/,
            contract=>qr/requires n != 0/,manifest=>qr/Calculator\.sum\/2/);
for my $target (sort keys %needle) {
    my $a=generate($target,$src);
    like($a->{data},$needle{$target},"$target syntax");
    my $m=NeoTMG::IDL::decode($a->{data});
    is(NeoTMG::IDL::run($m,'factorial',[0],100),1,"$target zero");
    is(NeoTMG::IDL::run($m,'factorial',[25],1000),'15511210043330985984000000',"$target bigint");
    is(NeoTMG::IDL::run($m,'sum',[8,9],100),17,"$target dec/branch");
    fails(sub {NeoTMG::IDL::run($m,'positive',[0],20)},qr/contract rejected/,"$target contract");
    unlike(generate($target,$src,plain=>1)->{data},qr/NeoIDL/,"$target plain");
}
for my $pair (
    ['module A; fn a():Missing;',qr/unknown result/],
    ['module A; record B { z:i32; z:u32; }',qr/duplicate/],
    ['module A; fn b():u32 { goto foo; return 0; }',qr/unknown label/],
    ['module A; fn x():string { return 0; }',qr/integer/],
    ['module A; fn x():u32 { inc n; }',qr/missing return/],
    ['module A; fn x():u32 { nope; }',qr/unknown instruction/],
    ['module A; fn x(a:u32):u32 { return a; } @',qr/input/]
) { fails(sub {generate('webidl',$pair->[0])},$pair->[1],$pair->[0]) }
my $loop=generate('contract','module A; fn f():u32 { loop: goto loop; return 0; }');
fails(sub { NeoTMG::IDL::run($loop->{model},'f',[],7) },qr/step limit/,'infinite loop budget');
fails(sub { generate('contract',$src,checks=>[$sdk->{validator}{implemented}]) },qr/no body/,'validation plugin');
my $json=generate('json',$src);
is(generate('wit',$json->{data},frontend=>'json')->{data},generate('wit',$src)->{data},'IR round trip');
my $rerender=$sdk->pipeline(generate('webidl',$src),['idl-ir','idlgen:proto3']);
is($rerender->{data},generate('proto3',$src,plain=>1)->{data},'pipeline retarget');
my $dir=tempdir(CLEANUP=>1);
my $out="$dir/output";
my $a=$sdk->translate(NeoTMG::read_file('examples/postfix.t'),'2+3*4');
$sdk->pipeline($a,['postfix-ir'],"file:$out");
my $ir=decode_json(NeoTMG::read_file($out));
is_deeply([map {$_->{op}} @{$ir->{ops}}],[qw(const const const mul add)],'SSA precedence');
is_deeply($ir->{ops}[-1]{args},['%0','%3'],'SSA references');
fails(sub {$sdk->pipeline($a,['missing'],"file:$out")},qr/unknown pass/,'failed pass');
is_deeply(decode_json(NeoTMG::read_file($out)),$ir,'failed pass preserved target');
is($sdk->pipeline($a,['exec:/bin/cat'])->{data},$a->{data},'process transport');
is($sdk->pipeline({kind=>'src',data=>'1+2'},['tmg:examples/postfix.t'])->{data},"1 2 +\n",'TMG pass');
$sdk->load('examples/extensions/LineIDL.pl');
like(generate('webidl',NeoTMG::read_file('examples/sensor.lines'),frontend=>'lines')->{data},
     qr/double temperature\(\);/,'custom IDL frontend');
is(generate('contract',"module A;\r\nfn f():u32;\r\n")->{model}{name},'A','CRLF source');
my $fresh=NeoTMG->new->load('plugins/IDLGen/IDLGen.pl');
is($fresh->call(generator=>'idlgen',$src,{target=>'json'})->{data},$json->{data},'independent plugin instance');
done_testing;
