use strict;
use warnings;
use Config;
use File::Spec;
use File::Temp qw(tempdir);
use Text::ParseWords qw(shellwords);
use Test::More;
use NeoTMG;

unless (eval { require NeoTMG::Native; 1 }) {
    plan skip_all=>'native bridge unavailable (make native)'
        if $@=~/Can't locate loadable object for module NeoTMG::Native/;
    die $@;
}

my $dir=tempdir(CLEANUP=>1);
my $plugin=File::Spec->catfile($dir,"native.$Config{dlext}");
my @cc=shellwords($Config{cc});
system(@cc,'-std=c99','-shared','-fPIC','-ISDK','examples/extensions/native.c','-o',$plugin)==0
    or BAIL_OUT('could not build the native example');

my $sdk=NeoTMG->new;
is($sdk->load_native($plugin),$sdk,'load all native plugin entries');

my $parser=$sdk->compile("header\0",parser=>'prefix');
is_deeply($parser->run("header\0A\0\xff"),
    {kind=>'text',data=>"A\0\xff",diagnostic=>''},'parser accepts separate binary grammar and input');
is($parser->run("header\0")->{data},'','parser instance can be reused and emit an empty result');
eval { $parser->run('wrong header') };
like($@,qr/input does not match the grammar prefix/,'native parser diagnostic propagates as an exception');

my $grammar=NeoTMG::read_file('examples/extensions/word.t');
is($sdk->translate($grammar,'sample',render=>1)->{data},"SAMPLE\n",'native action uses the scanner word');
eval { $sdk->translate($grammar,'reject',render=>1) };
like($@,qr/loud/,'native action can reject a match');
is($sdk->translate('main: <x> = { <accepted> * };','x',render=>1)->{data},
    "accepted\n",'loading an alternate parser does not replace default TMG');

my $binary={kind=>'bytes',data=>"\0\xff",model=>{stale=>1}};
is_deeply($sdk->pipeline($binary,['surround:|']),{data=>"|\0\xff|",kind=>'bytes'},
    'native pass appends byte output and discards stale model data');
is($sdk->pipeline($binary,['surround:'])->{data},$binary->{data},'a present empty argument is valid');
eval { $sdk->pipeline($binary,['surround']) };
like($@,qr/surround needs a delimiter/,'pass can distinguish a missing argument');

eval { $sdk->pipeline({kind=>'bytes',data=>('a' x 70_000)},['surround:|']) };
like($@,qr/allocator failed for input scratch/,'plugin allocator enforces its allocation limit');
is($sdk->pipeline($binary,['surround:|'])->{data},"|\0\xff|",'allocator failure leaves the plugin usable');

my $assembly=$sdk->pipeline({kind=>'text',data=>'one'},['select:constant:x86-64']);
is($assembly->{kind},'assembly','native selector creates an assembly artifact');
like($assembly->{data},qr/^\s*movl \$1, %eax$/m,'selector emits the x86-64 constant instruction');
eval { $sdk->pipeline({kind=>'text',data=>'one'},['select:constant:arm']) };
like($@,qr/constant selector supports only x86-64/,'selector-specific argument is forwarded');

my $duplicate=NeoTMG->new;
$duplicate->register(selector=>constant=>sub {});
eval { $duplicate->load_native($plugin) };
like($@,qr/duplicate selector constant/,'native entries observe the SDK duplicate rules');
ok(!exists $duplicate->{parser}{prefix},'a duplicate does not partially register the plugin');

my $grammar_file=File::Spec->catfile($dir,'prefix.grammar');
open my $file,'>:raw',$grammar_file or die "$grammar_file: $!";
print {$file} "header\0" or die "$grammar_file: $!";
close $file or die "$grammar_file: $!";
my $cli=NeoTMG::command("header\0zero",$^X,'bin/neotmg','translate',$grammar_file,'-',
    '--native-plugin',$plugin,'--parser','prefix','--pass','select:constant');
like($cli,qr/^\s*xorl %eax, %eax$/m,'CLI loads the plugin and chains its parser and selector');

done_testing;
