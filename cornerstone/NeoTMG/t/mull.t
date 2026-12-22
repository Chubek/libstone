use strict;
use warnings;
use Test::More;
use File::Spec;
use File::Temp qw(tempdir);
use JSON::PP ();
use NeoTMG;

my $sdk=NeoTMG->new;
my $cmd=$ENV{NEOTMG_MULL}//"$sdk->{root}/build/neo-mull";
my @candidates=$cmd =~ m{/} ? ($cmd) :
    map { File::Spec->catfile(length($_) ? $_ : '.', $cmd) } File::Spec->path;
plan skip_all => 'MuLL bridge unavailable (make mull)' unless grep { -f $_ && -x _ } @candidates;

my $dir=tempdir(CLEANUP=>1);
my $ext='examples/extensions';

sub fixture {
    my ($name,$content)=@_;
    my $path="$dir/$name";
    open my $f,'>:raw',$path or die "$path: $!";
    print {$f} $content or die "$path: $!";
    close $f or die "$path: $!";
    return $path;
}

sub cli {
    open my $child,'-|',$^X,'bin/neotmg',@_ or die "neotmg: $!";
    binmode $child,':raw' or die "neotmg: $!";
    local $/;
    my $result=<$child>//'';
    close $child or die "neotmg @_ failed ($?)";
    return $result;
}

my $bytes="ab\0\xff\n\$E?";
my $transformed="AB\0\xff\n\$E?";
my $artifact={data=>$bytes,kind=>'bytes'};
is($sdk->script(mull=>"$ext/mull-upper.mull",$artifact),$transformed,
   'script accepts and returns raw bytes');
is_deeply($sdk->pipeline($artifact,["mull:$ext/mull-upper.mull"]),
          {data=>$transformed,kind=>'bytes'},'pass preserves artifact kind');
my $all_bytes=pack('C*',0..255) x 300;
my $echo=fixture('echo.mull','return data;');
is($sdk->script(mull=>$echo,{data=>$all_bytes,kind=>'bytes'}),$all_bytes,
   'all byte values and payloads larger than pipe capacity round-trip');
is($sdk->script(mull=>$echo,{data=>'',kind=>'bytes'}),'','empty result succeeds');

my $inspect=fixture('model.mull',<<'MULL');
G:Assert(kind == "bytes");
G:Assert(model:missing == nil and model:flag == true and model:number == 42);
G:Assert(model:fraction == 0.12345678901234567);
G:Assert(model:list[0] == "42");
return model:list[1]["two words"];
MULL
is($sdk->script(mull=>$inspect,{%$artifact,model=>{
    missing=>undef,flag=>JSON::PP::true,number=>42,fraction=>0.12345678901234567,
    list=>['42',{'two words'=>$bytes}],
}}),$bytes,'typed model retains nested byte strings and numeric-looking text');

my $word=fixture('word','sample');
is(cli('translate',"$ext/word.t",$word,'--render','--action',"loud=mull:$ext/mull-upper.mull"),
   "SAMPLE\n",'CLI action transforms current word');

my $generated=cli('idl','api','examples/math.neo','--plain','--backend',"api=mull:$ext/mull-api.mull");
like($generated,qr/^sum\(u64, u64\) -> u64$/m,'CLI backend reads nested IDL model');

my $grammar=fixture('delimiter',",\n");
my $input=fixture('fields',"\x00first,\xffsecond");
is(cli('translate',$grammar,$input,'--parser','fields','--parser-script',"fields=mull:$ext/mull-delimited.mull"),
   "\x00first\n\xffsecond\n",'CLI parser receives grammar and input and returns bytes');

my $syntax=fixture('bad syntax.mull',"val x <- 3;\nreturn +;\n");
eval { $sdk->script(mull=>$syntax,$artifact) };
like($@,qr/\Q$syntax\E:2:\d+:/,'syntax diagnostics carry the original path and position');

my $runtime=fixture('bad runtime.mull',"val zero <- 0;\nreturn 1 / zero;\n");
eval { $sdk->script(mull=>$runtime,$artifact) };
like($@,qr/\Q$runtime\E:2:\d+: division by zero/,'runtime diagnostics reach the caller');

my $number=fixture('number.mull','return 42;');
eval { $sdk->script(mull=>$number,$artifact) };
like($@,qr/\Q$number\E: expected a string result, got number/,'non-string results give a diagnostic');

{
    local $ENV{NEOTMG_MULL}="$dir/no-bridge";
    eval { $sdk->script(mull=>$echo,$artifact) };
    like($@,qr/\Q$ENV{NEOTMG_MULL}\E/,'missing bridge gives an executable-path diagnostic');
}

done_testing;
