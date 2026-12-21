use strict;
use warnings;
use Test::More;
use File::Temp qw(tempdir);
use Cwd qw(getcwd);
my $dir=tempdir(CLEANUP=>1);
my $cwd=getcwd();
for my $name (qw(postfix symbols list equal)) {
    open my $cmd,'-|',$^X,'bin/tmg','--compile',"examples/$name.t" or die $!;
    open my $out,'>',"$dir/$name.pl" or die $!;
    print $out $_ while <$cmd>;
    close $out;
    ok(close($cmd),"export $name");
}
chdir $dir or die $!;
for my $case (['postfix','3-2*5',"3 2 5 * -\n"],['symbols','z f z',"1 z\n2 f\n1 z\n"],
              ['list','a,b',"2 items\n"],['equal','aabbcc',"accepted\n"]) {
    my ($name,$str,$want)=@$case;
    open my $in,'>','input' or die $!;
    print $in $str;
    close $in;
    open my $cmd,'-|',$^X,"$name.pl",'input' or die $!;
    local $/;
    is(scalar <$cmd>,$want,"standalone $name");
    ok(close($cmd),"exit status $name");
}
chdir $cwd or die $!;
done_testing;
