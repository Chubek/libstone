use strict;
use warnings;
use Config;
use File::Spec;
use File::Temp qw(tempdir);
use Test::More;
use NeoTMG;
use NeoTMG::Codegen;

my $sdk=NeoTMG->new;
my $bridge=$ENV{NEOTMG_CODEGEN}//"$sdk->{root}/build/neo-codegen";
my $cc=$ENV{NEOTMG_CC}//'cc';
my $have=sub { my ($cmd)=@_; return -x $cmd if $cmd=~m{/}; return scalar grep {-x "$_/$cmd"} split /:/,$ENV{PATH} };
plan skip_all=>'native backend bridge unavailable (make codegen)' unless $have->($bridge);
plan skip_all=>'Linux x86-64 C toolchain unavailable' unless $^O eq 'linux' && $Config{archname}=~/\Ax86_64/ && $have->($cc);

my $dir=tempdir(CLEANUP=>1);
my $artifact=sub {{kind=>'ssa',data=>NeoTMG::json($_[0])}};
my $operation=sub {
    my ($id,$op,@args)=@_;
    return $op eq 'const' ? {id=>$id,op=>$op,value=>$args[0]} : {id=>$id,op=>$op,args=>\@args};
};
my $block=sub {
    my ($label,$params,$ops,$term)=@_;
    return {label=>$label,params=>$params,ops=>$ops,term=>$term};
};
my $asm='';
sub add_fn {
    my ($name,$ir)=@_;
    my $out=$sdk->pipeline($artifact->($ir),['select']);
    is($out->{kind},'assembly',"$name selection");
    my $text=$out->{data};
    if ($ENV{NEOTMG_REQUIRE_FIRESTONE}) {
        like($text,qr/^# NeoTMG Firestone typed SSA verified; parallel-copy resolver enabled/m,
             "$name actual Firestone profile");
    }
    $text=~s/\bneotmg_entry\b/$name/g;
    $text=~s/\.Lneo_/.L${name}_/g; # local labels must remain distinct in combined fixture
    $asm.=$text;
}
my @binary=qw(add sub mul sdiv udiv srem urem and or xor shl lshr ashr
              eq ne slt sle sgt sge ult ule ugt uge);
for my $op (@binary) {
    add_fn("neo_$op",{params=>['%0','%1'],ops=>[$operation->('%2',$op,'%0','%1')],result=>'%2'});
}
for my $op (qw(copy neg not)) {
    add_fn("neo_$op",{params=>['%0'],ops=>[$operation->('%1',$op,'%0')],result=>'%1'});
}
add_fn('neo_deaddiv',{params=>['%0','%1'],ops=>[$operation->('%2','sdiv','%0','%1')],result=>'%0'});
add_fn('neo_factorial',{params=>['%0'],blocks=>[
    $block->('entry',[],[$operation->('%1','const','1'),$operation->('%2','const','0')],
        {op=>'br',target=>'loop',args=>['%0','%1']}),
    $block->('loop',['%3','%4'],[$operation->('%5','eq','%3','%2')],
        {op=>'condbr',cond=>'%5',then=>'finished',then_args=>['%4'],else=>'body'}),
    $block->('finished',['%6'],[],{op=>'return',value=>'%6'}),
    $block->('body',[],[$operation->('%7','mul','%4','%3'),$operation->('%8','sub','%3','%1')],
        {op=>'br',target=>'loop',args=>['%8','%7']}),
]});
add_fn('neo_swap',{params=>['%0','%1','%2'],blocks=>[
    $block->('entry',[],[$operation->('%3','const','0'),$operation->('%4','const','1'),
        $operation->('%5','const','100')], {op=>'br',target=>'loop',args=>['%0','%1','%2']}),
    $block->('loop',['%6','%7','%8'],[$operation->('%9','eq','%8','%3')],
        {op=>'condbr',cond=>'%9',then=>'finished',else=>'body'}),
    $block->('body',[],[$operation->('%10','sub','%8','%4')],
        {op=>'br',target=>'loop',args=>['%7','%6','%10']}),
    $block->('finished',[],[$operation->('%11','mul','%6','%5'),$operation->('%12','add','%11','%7')],
        {op=>'return',value=>'%12'}),
]});
add_fn('neo_branchtrap',{params=>['%0','%1'],blocks=>[
    $block->('entry',[],[],{op=>'condbr',cond=>'%1',then=>'divide',else=>'safe'}),
    $block->('divide',[],[$operation->('%2','sdiv','%0','%1')],{op=>'return',value=>'%2'}),
    $block->('safe',[],[],{op=>'return',value=>'%0'}),
]});
# Both branch arms can target the same block with different phi operands.
add_fn('neo_same_target',{params=>['%0','%1','%2'],blocks=>[
    $block->('entry',[],[],{op=>'condbr',cond=>'%0',then=>'joined',then_args=>['%1'],
        else=>'joined',else_args=>['%2']}),
    $block->('joined',['%3'],[],{op=>'return',value=>'%3'}),
]});
add_fn('neo_stackargs' ,{params=>[map {"%$_"} 0..7],
    ops=>[$operation->('%8','sub','%6','%7')],result=>'%8'});
add_fn('neo_returnmin',{ops=>[$operation->('%0','const','-9223372036854775808')],result=>'%0'});
my $afile=File::Spec->catfile($dir,'fixtures.s');
open my $f,'>:raw',$afile or die "$afile: $!";
print {$f} $asm; close $f or die "$afile: $!";

my $runner=File::Spec->catfile($dir,'runner');
my $c=<<'END_C';
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <unistd.h>
#include <stdlib.h>
typedef uint64_t U;
typedef int64_t S;
#define BINARY(x) extern U neo_##x(U,U);
BINARY(add) BINARY(sub) BINARY(mul) BINARY(sdiv) BINARY(udiv)
BINARY(srem) BINARY(urem) BINARY(and) BINARY(or) BINARY(xor)
BINARY(shl) BINARY(lshr) BINARY(ashr) BINARY(eq) BINARY(ne)
BINARY(slt) BINARY(sle) BINARY(sgt) BINARY(sge) BINARY(ult)
BINARY(ule) BINARY(ugt) BINARY(uge) BINARY(deaddiv) BINARY(branchtrap)
extern U neo_copy(U),neo_neg(U),neo_not(U),neo_factorial(U),neo_swap(U,U,U);
extern U neo_stackargs(U,U,U,U,U,U,U,U),neo_returnmin(void),neo_same_target(U,U,U);
static S signed_value(U bits) { S out; memcpy(&out,&bits,sizeof(out)); return out; }
static U seed=UINT64_C(0xbeba51f6351f2cfa);
static U random_value(void) { seed^=seed<<13;seed^=seed>>7;seed^=seed<<17;return seed; }
#define CHECK(got,expect) do { U actual=(got), expected=(U)(expect); if (actual!=expected) { fprintf(stderr,"line %d: %s: %llx != %llx\n",__LINE__,#got,(unsigned long long)actual,(unsigned long long)expected);return 1; } } while (0)
static int traps(U (*fn)(U,U),U a,U b) {
    pid_t pid=fork(); if(pid<0) return 0;
    if(pid==0) { (void)fn(a,b); _exit(0); }
    int status=0; if(waitpid(pid,&status,0)<0)return 0;
    return WIFSIGNALED(status)&&WTERMSIG(status)==SIGFPE;
}
int main(void) {
    struct rlimit zero={0,0}; setrlimit(RLIMIT_CORE,&zero);
    for(unsigned i=0;i<4096;i++) {
        const U a=random_value(),b=random_value();const unsigned n=(unsigned)(b&63);
        const S sa=signed_value(a),sb=signed_value(b);
        CHECK(neo_add(a,b),a+b);CHECK(neo_sub(a,b),a-b);CHECK(neo_mul(a,b),a*b);
        if(b){CHECK(neo_udiv(a,b),a/b);CHECK(neo_urem(a,b),a%b);}
        if(sb && !(sa==INT64_MIN && sb==-1)){CHECK(neo_sdiv(a,b),sa/sb);CHECK(neo_srem(a,b),sa%sb);}
        CHECK(neo_and(a,b),a&b);CHECK(neo_or(a,b),a|b);CHECK(neo_xor(a,b),a^b);
        CHECK(neo_shl(a,b),a<<n);CHECK(neo_lshr(a,b),a>>n);
        U ashr=a>>n;
        if(n&&(a>>63))ashr|=UINT64_MAX<<(64-n);
        CHECK(neo_ashr(a,b),ashr);
        CHECK(neo_eq(a,b),a==b);CHECK(neo_ne(a,b),a!=b);
        CHECK(neo_slt(a,b),sa<sb);CHECK(neo_sle(a,b),sa<=sb);
        CHECK(neo_sgt(a,b),sa>sb);CHECK(neo_sge(a,b),sa>=sb);
        CHECK(neo_ult(a,b),a<b);CHECK(neo_ule(a,b),a<=b);
        CHECK(neo_ugt(a,b),a>b);CHECK(neo_uge(a,b),a>=b);
        CHECK(neo_copy(a),a);CHECK(neo_neg(a),0-a);CHECK(neo_not(a),~a);
    }
    for(U n=0,fact=1;n<30;n++){if(n)fact*=n;CHECK(neo_factorial(n),fact);}
    CHECK(neo_swap(1,2,0),102);CHECK(neo_swap(1,2,1),201);CHECK(neo_swap(1,2,2),102);
    CHECK(neo_swap(1,2,3),201);CHECK(neo_stackargs(0,0,0,0,0,0,99,1),98);
    CHECK(neo_returnmin(),UINT64_C(1)<<63);
    CHECK(neo_same_target(1,11,22),11);CHECK(neo_same_target(0,11,22),22);
    CHECK(neo_sdiv(-9,2),-4);CHECK(neo_srem(-9,2),-1);
    CHECK(neo_branchtrap(42,0),42);CHECK(neo_branchtrap(42,2),21);
    CHECK(traps(neo_deaddiv,17,0),1);
    CHECK(traps(neo_deaddiv,UINT64_C(1)<<63,UINT64_MAX),1);
    CHECK(traps(neo_srem,UINT64_C(1)<<63,UINT64_MAX),1);
    CHECK(traps(neo_udiv,1,0),1);CHECK(traps(neo_urem,1,0),1);
    return 0;
}
END_C
NeoTMG::command($c,$cc,'-std=c11','-O2','-x','c','-','-x','assembler',$afile,'-o',$runner);
is(NeoTMG::command('',$runner),'','4096 differential input pairs across 26 operations; CFG, ABI, signed limits, eager traps');

my $reject=sub {
    my ($ir,$pattern,$name)=@_;
    # The bridge's stderr is inherited by NeoTMG::command. Capture it directly
    # in a child pipe for assertions by using a temporary output file.
    my $wire=eval { NeoTMG::Codegen::ssa_text($artifact->($ir)) };
    if ($@) { like($@,$pattern,$name); return }
    my $error=File::Spec->catfile($dir,'error');
    my $input=File::Spec->catfile($dir,'input');
    open my $in,'>:raw',$input or die $!; print {$in} $wire; close $in or die $!;
    my $pid=fork(); die $! unless defined $pid;
    unless ($pid) {
        open STDIN,'<:raw',$input or die $!;
        open STDERR,'>:raw',$error or die $!;
        open STDOUT,'>',File::Spec->devnull or die $!;
        exec {$bridge} $bridge or die $!;
    }
    waitpid($pid,0); isnt($?,0,"$name status");
    like(NeoTMG::read_file($error),$pattern,$name);
};
$reject->({ops=>[$operation->('%0','add','%1','%1'),$operation->('%1','const',0)],result=>'%0'},
    qr/does not dominate/,'forward reference rejected');
$reject->({ops=>[$operation->('%0','const','9223372036854775808')],result=>'%0'},
    qr/invalid signed/,'out-of-range constant rejected');
$reject->({params=>['%0','%0'],ops=>[],result=>'%0'},qr/duplicate definition/,'duplicate parameter rejected');
$reject->({blocks=>[$block->('entry',[],[],{op=>'br',target=>'missing'})]},qr/undefined block/,'unknown block rejected');
$reject->({params=>['%0'],blocks=>[
    $block->('entry',[],[],{op=>'br',target=>'finish'}),
    $block->('finish',['%1'],[],{op=>'return',value=>'%1'}),
]},qr/edge argument count/,'wrong edge arity rejected');
$reject->({params=>['%0'],blocks=>[
    $block->('entry',[],[],{op=>'condbr',cond=>'%0',then=>'a',else=>'b'}),
    $block->('a',[],[$operation->('%1','const',1)],{op=>'br',target=>'b'}),
    $block->('b',[],[],{op=>'return',value=>'%1'}),
]},qr/does not dominate/,'non-dominating branch value rejected');
$reject->({params=>['%0'],blocks=>[
    $block->('entry',[],[],{op=>'return',value=>'%0'}),
    $block->('unused',[],[],{op=>'return',value=>'%0'}),
]},qr/unreachable block/,'unreachable block rejected');
$reject->({blocks=>[$block->("entry\n.inject",[],[],{op=>'br',target=>'entry'})]},qr/invalid SSA block/,'label injection rejected');
done_testing;
