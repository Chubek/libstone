use strict;
use warnings;
use Config;
use Test::More;
use File::Temp qw(tempdir);
use NeoTMG;
my $dir=tempdir(CLEANUP=>1);
sub cli {
    open my $cmd,'-|',$^X,'bin/neotmg',@_ or die $!;
    local $/;
    my $text=<$cmd>//'';
    close $cmd or die "neotmg @_ failed\n";
    return $text;
}
my $ext='examples/extensions';
my $input='examples/math.neo';
my $custom=cli('idl','bus',$input,'--spec',"$ext/custom.json");
like($custom,qr/call sum\(a=counter, b=counter\) -> counter/,'custom type map');
is(cli('idl','wit',$input,'-o',"$dir/file"),'','file output');
is(cli('run',"$dir/file",'sum',3,4),"7\n",'run generated file');
is(cli('idl','manifest',$input,'--plain','--plugin',"$ext/Tools.pl"),
   "Calculator.describe/1\nCalculator.factorial/1\nCalculator.sum/2\nCalculator.positive/1\n",'SDK generator');
sub have {
    my $cmd=shift;
    return -x $cmd if $cmd=~m{/};
    return scalar grep {-x "$_/$cmd"} split /:/,$ENV{PATH};
}
for my $lang (qw(lua ccamr)) {
    my $cmd=$lang eq 'lua' ? ($ENV{NEOTMG_LUA}//'lua') : ($ENV{NEOTMG_CCAMR}//'bin/neo-ccamr');
    SKIP: {
        skip "$lang unavailable",3 unless have($cmd);
        my $api=cli('idl','api',$input,'--plain','--backend',"api=$lang:$ext/api.lua");
        like($api,qr/sum\(u64, u64\) -> u64/,"$lang scripted generator");
        my $s=NeoTMG->new;
        is($s->pipeline({data=>"ab\ncd",kind=>'test'},["$lang:$ext/upper.lua"])->{data},"AB\nCD","$lang pass");
        open my $f,'>',"$dir/word" or die $!;
        print $f 'sample'; close $f;
        is(cli('translate',"$ext/word.t","$dir/word",'--render','--action',"loud=$lang:$ext/upper.lua"),"SAMPLE\n","$lang action");
    }
}
SKIP: {
    skip 'xtlsh unavailable',2 unless have($ENV{NEOTMG_XTL}//'xtlsh');
    my $index=cli('idl','index',$input,'--plain','--backend',"index=txl:$ext/index.txl");
    like($index,qr/export factorial/,'Xtl generator');
    my $str=q{[$data] "x" \ \n};
    is(NeoTMG->new->pipeline({kind=>'source',data=>$str},["xtl:$ext/banner.txl"])->{data},"// transformed source\n$str",'Xtl data quoting');
}
SKIP: {
    skip 'LibDSL codegen bridge unavailable',3 unless have($ENV{NEOTMG_CODEGEN}//'build/neo-codegen');
    my $expression="$dir/expression";
    open my $f,'>',$expression or die "$expression: $!";
    print $f "2+3*4\n";
    close $f or die "$expression: $!";
    my @pipeline=('translate','examples/postfix.t',$expression,
                  '--plugin',"$ext/Tools.pl",'--pass','postfix-ir');
    like(cli(@pipeline,'--pass','select'),qr/\bimulq\b/,'LibDSL selects a multiply instruction');
    my $cc=$ENV{NEOTMG_CC}//'cc';
    skip 'Linux x86-64 C toolchain unavailable',2
        unless $^O eq 'linux' && $Config{archname}=~/\Ax86_64/ && have($cc);
    my $object="$dir/math.o";
    is(cli(@pipeline,'--pass','native','-o',$object),'','native pass writes the object to the file sink');
    my $runner="$dir/run-math";
    my $source=<<'END';
#include <stdint.h>
extern int64_t neotmg_entry(void);
int main(void) { return neotmg_entry() != 14; }
END
    NeoTMG::command($source,$cc,'-x','c','-','-x','none',$object,'-o',$runner);
    is(NeoTMG::command('',$runner),'','linked NeoTMG code computes the expected value');
}
done_testing;
