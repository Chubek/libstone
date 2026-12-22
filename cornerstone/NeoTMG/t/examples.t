use strict;
use warnings;
use Test::More;
use TMG;
sub example {
    open my $f,'<',"examples/$_[0].t" or die $!;
    local $/;
    return TMG->new(scalar <$f>);
}
my $p=example('postfix');
for my $case (['12+3*4','12 3 4 * +'],['(2+3)*4','2 3 + 4 *'],
              ['10-3-2','10 3 - 2 -'],[" 5 / ( 2 * 4 )\n",'5 2 4 * /']) {
    is($p->run($case->[0])->{output},"$case->[1]\n",$case->[0]);
}
for ('3+', '(1', '1 2', '1+x', '') {
    my $r=$p->run($_);
    ok(!$r->{ok} && !length($r->{output}),"reject invalid expression '$_'");
}
my $s=example('symbols');
is($s->run('one two one')->{output},"1 one\n2 two\n1 one\n",'intern');
is($s->run('two')->{output},"1 two\n",'fresh state');
my $l=example('list');
is($l->run("a,bc, def\n")->{output},"3 items\n",'named parameters');
ok(!$l->run('a,')->{ok},'trailing separator');
my $e=example('equal');
for my $n (0..10) {
    my $str=('a'x$n).('b'x$n).('c'x$n);
    is($e->run($str)->{output},"accepted\n","equal counts $n");
    ok(!$e->run($str.'c')->{ok},"extra c $n");
}
my $lr=TMG->new('start: stack <x> = { <x> } goto(second);
second: stack = { 1 <y> } unstack(1) gotab(start,finish,0,error);
finish: accept;
error: fail;');
is($lr->run('x',render=>1)->{output},'xy','state dispatch and reduction');
is(TMG->new('m: append(<abc>) scopy;')->run('',render=>1)->{output},'abc','append');
done_testing;
