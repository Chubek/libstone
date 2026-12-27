use strict;
use warnings;
use Test::More;
use NeoTMG;
use NeoTMG::IDL;
use NeoTMG::IDL::Wire;
use JSON::PP;
use File::Temp qw(tempdir);
use Cwd qw(abs_path);
my $sdk=NeoTMG->new->load('plugins/IDLGen/IDLGen.pl');
sub gen {
    my ($target,$src,%opts)=@_;
    return $sdk->call(generator=>'idlgen',$src,{target=>$target,%opts});
}
sub rejects {
    my ($f,$re,$title)=@_;
    eval {$f->()};
    like($@,$re,$title);
}
my $model_src='module M; record R { a:u32=17; b:string=3; } fn echo(x:R=12):R;';
my $model=gen('json',$model_src)->{model};
is_deeply(NeoTMG::IDL::field_ids($model->{records}[0]{fields}),[17,3],'explicit field ids');
my $p=gen('proto3',$model_src,plain=>1)->{data};
like($p,qr/uint32 a = 17;/,'protobuf preserves explicit field id');
like($p,qr/string b = 3;/,'protobuf preserves explicit field id independent of order');
like($p,qr/\.R x = 12;/,'named types explicitly resolved, argument id preserved');
my $reordered=gen('json','module M; record R { b:string=3; a:u32=17; } fn echo(x:R=12):R;')->{model};
is_deeply(NeoTMG::IDL::Wire::compatibility($model,$reordered),[],'explicit ids stable under reorder');
my $changed=gen('json','module M; record R { a:u32=18; b:string=3; } fn echo(x:R=12):R;')->{model};
is_deeply(NeoTMG::IDL::Wire::compatibility($model,$changed),['R.a field id changed'],'wire compatibility catches renumbering');
my $added=gen('json','module M; record R { a:u32=17; b:string=3; c:u32=5; } fn echo(x:R=12):R;')->{model};
is_deeply(NeoTMG::IDL::Wire::compatibility($model,$added),['added required R.c'],'required member additions are incompatible');
my $mixed=gen('json','module M; record R { a:u32; b:u32=1; c:u32; }')->{model};
is_deeply(NeoTMG::IDL::field_ids($mixed->{records}[0]{fields}),[2,1,3],'implicit ids skip explicit assignments');
for my $invalid ('0','19000','19999','536870912','999999999999999999999999999999') {
    rejects(sub {gen('json',"module M; record R { a:u32=$invalid; }")},qr/field id/i,"invalid id $invalid");
}
rejects(sub {gen('json','module M; record R { a:u32=1; b:u32=01; }')},qr/duplicate field id/,'canonical duplicate field ids');
my $shape='{"name":"M","records":[{"name":"R","args":[]}],"methods":[]}';
rejects(sub {gen('json',$shape,frontend=>'json')},qr/invalid record shape/,'record cannot masquerade as method');
rejects(sub {gen('json','{"name":"M","records":[null],"methods":[]}',frontend=>'json')},qr/invalid record shape/,'null entry rejected');
rejects(sub {gen('json','{"name":"M","records":[],"methods":[{"name":"f","args":[],"type":"u32","code":[null]}]}',frontend=>'json')},qr/invalid instruction/,'invalid instruction shape rejected');
rejects(sub {gen('json','{"name":"M","records":[],"methods":[{"name":"f","args":[{"name":"x","type":[]}],"type":"u32"}]}',frontend=>'json')},qr/unknown type/,'unstructured type rejected');
my $cycle='module M; record A { b:B; } record B { a:A; }';
for my $target (qw(wit webidl contract)) {
    rejects(sub {gen($target,$cycle)},qr/recursive required records/,"$target rejects impossible recursive by-value type");
}
like(gen('proto3',$cycle,plain=>1)->{data},qr/\.B b = 1;/,'protobuf recursive schema permitted');
like(gen('typescript',$cycle,plain=>1)->{data},qr/b: B;/,'TS recursive schema permitted');
rejects(sub {gen('typescript','module M; record Uint8Array { x:u32; }')},qr/reserved typescript/,'TS builtin cannot be shadowed');
rejects(sub {gen('webidl','module M; record DOMString { x:u32; }')},qr/reserved webidl/,'WebIDL builtin cannot be shadowed');
rejects(sub {gen('wit','module M; record Xy { x:u32; } record xy { y:u32; }')},qr/target name collision/,'WIT normalized names collision');
rejects(sub {gen('proto3','module fRequest; fn f():u32;')},qr/generated message name collision/,'protobuf module wrapper name collision');

my $contract=gen('contract','module M; fn f(n:u32):u32 { require n; set local, 1; require local; return n; }',plain=>1)->{data};
like($contract,qr/requires n != 0/,'entry argument condition emitted');
unlike($contract,qr/requires local/,'runtime requirement not misrepresented as precondition');
my $post=gen('contract','module M; fn f(n:u32):u32 { inc n; require n; return n; }',plain=>1)->{data};
unlike($post,qr/requires/,'mutated argument test is not a precondition');

my $wire=gen('json','module M; record P { num:i64; flag:bool; raw:bytes; } fn identity(x:P):P; fn step(n:u32):u32 { inc n; return n; } fn signed(n:i32):i32 { return n; }')->{model};
my $arg={num=>'-9223372036854775808',flag=>JSON::PP::true,raw=>[0,255]};
is_deeply(NeoTMG::IDL::Wire::marshal_args($wire,'identity',{x=>$arg}),[$arg],'named structured arguments validated');
is_deeply(NeoTMG::IDL::Wire::marshal_result($wire,'identity',$arg),$arg,'structured result validated');
rejects(sub {NeoTMG::IDL::Wire::marshal_args($wire,'identity',[{%$arg,num=>'9223372036854775808'}])},qr/i64 range/,'overflowing signed boundary rejected');
rejects(sub {NeoTMG::IDL::Wire::marshal_args($wire,'identity',[{%$arg,flag=>1}])},qr/boolean/,'bool requires JSON logical value');
rejects(sub {NeoTMG::IDL::Wire::marshal_args($wire,'identity',[{%$arg,raw=>[256]}])},qr/expected byte/,'byte array bounds');
rejects(sub {NeoTMG::IDL::Wire::marshal_args($wire,'identity',[{num=>'0',flag=>JSON::PP::false}])},qr/missing required/,'missing member');
rejects(sub {NeoTMG::IDL::Wire::marshal_result($wire,'identity',{%$arg,extra=>1})},qr/unknown record member/,'unknown member');
rejects(sub {NeoTMG::IDL::Wire::invoke($wire,'step',['4294967295'])},qr/u32 range exceeded/,'result overflow rejected at boundary');
is(NeoTMG::IDL::run($wire,'step',['4294967295'],10),'4294967296','legacy unbounded natural behavior retained');
rejects(sub {NeoTMG::IDL::Wire::invoke($wire,'signed',[-1])},qr/natural-counter.*negative/,'signed wire values are distinct from natural runtime semantics');
is_deeply(NeoTMG::IDL::Wire::marshal_args($wire,'signed',[-1]),['-1'],'signed marshalling accepts negative independently');
is(NeoTMG::IDL::Wire::invoke($wire,'step',{n=>'41'}),'42','checked call succeeds');
is(NeoTMG::IDL::Wire::validate_value($wire,'u64','18446744073709551615'),'18446744073709551615','u64 max exact');
rejects(sub {NeoTMG::IDL::Wire::validate_value($wire,'u64','18446744073709551616')},qr/range exceeded/,'u64 overflow exact');
rejects(sub {NeoTMG::IDL::Wire::validate_value($wire,'f32','1e40')},qr/range exceeded/,'f32 overflow rejected');
is(NeoTMG::IDL::Wire::validate_value($wire,'f32',3.5),3.5,'f32 finite marshalled');
my $recursive=gen('json','module M; record Node { next:Node; }')->{model};
my $cyclic_value={}; $cyclic_value->{next}=$cyclic_value;
rejects(sub {NeoTMG::IDL::Wire::validate_value($recursive,'Node',$cyclic_value)},qr/cyclic host value/,'recursive host values bounded');

my $encoded=NeoTMG::json($wire);
my $artifact={kind=>'json',data=>$encoded};
my $call=$sdk->pipeline($artifact,['idl-wire:step:[41]']);
is(decode_json($call->{data}),'42','pipeline checks wire call');
is($sdk->pipeline($artifact,['idl-ir'])->{kind},'neo-ir','IDL IR pass accepts JSON model as well as payload');
if ($sdk->can('typed_artifact')) {
    my $typed=$sdk->typed_artifact($artifact);
    my $ir=$sdk->pipeline($typed,['idl-ir']);
    is($ir->{kind},'neo-ir','typed IDL IR transition');
    is($sdk->pipeline($ir,['idlgen:proto3'])->{kind},'proto3','typed IDL target transition');
    is(decode_json($sdk->pipeline($typed,['idl-wire:step:[41]'])->{data}),'42','typed checked wire call');
}
my $dir=tempdir(CLEANUP=>1);
open my $old,'>',"$dir/old.json" or die $!;
print {$old} NeoTMG::json($model); close $old;
is($sdk->pipeline({kind=>'json',data=>NeoTMG::json($reordered)},["idl-compat:$dir/old.json"])->{kind},'json','compatibility guard succeeds for stable schema');
rejects(sub {$sdk->pipeline({kind=>'json',data=>NeoTMG::json($changed)},["idl-compat:$dir/old.json"])},qr/field id changed/,'compatibility guard rejects changed schema');

# Independent descriptor verification against real protoc, not just generated text.
my $tool=$ENV{PROTOC}//'protoc';
SKIP: {
    skip 'protoc unavailable',3 unless -x $tool || grep {-x "$_/$tool"} split /:/,$ENV{PATH};
    my $badname=gen('proto3','module M; record int32 { value:u32; } fn f():int32;',plain=>1)->{data};
    like($badname,qr/\.int32 value = 1;/,'record scalar collision qualified');
    open my $proto,'>',"$dir/qualified.proto" or die $!;
    print {$proto} $badname; close $proto;
    is(system($tool,"-I$dir","--descriptor_set_out=$dir/qualified.desc","$dir/qualified.proto"),0,'protoc accepts qualified record');
    my $desc=NeoTMG::command(NeoTMG::read_file("$dir/qualified.desc"),$tool,'--decode_raw');
    like($desc,qr/5: 11\s+6: "\.int32"/,'descriptor resolves TYPE_MESSAGE, not TYPE_INT32');
}
done_testing;
