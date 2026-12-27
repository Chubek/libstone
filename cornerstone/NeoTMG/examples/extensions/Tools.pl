package Example::Tools;
use strict;
use warnings;
use NeoTMG;
use JSON::PP;
sub {
    my ($sdk)=@_;
    $sdk->register(action=>hexword=>sub {
        my ($ctx)=@_;
        my $str=substr($ctx->{input},$ctx->{pos});
        return undef unless $str=~/\A0x([A-Fa-f0-9]{1,8})/;
        return {consume=>2+length($1),text=>hex($1)};
    });
    $sdk->register(generator=>manifest=>sub {
        my ($m)=@_;
        return {kind=>'manifest',marker=>'#',data=>join('',map {
            "$m->{name}.$_->{name}/".scalar(@{$_->{args}})."\n"
        } @{$m->{methods}})};
    });
    $sdk->register(validator=>'implemented'=>sub {
        for (@{$_[0]{methods}}) {
            die "no body for $_->{name}\n" unless exists $_->{code};
        }
    });
    # Consume postfix code, build an instruction list with SSA value names.
    $sdk->register(pass=>'postfix-ir'=>sub {
        my ($a)=@_;
        my (@stack,@ops);
        my %op=('+' => 'add','-' => 'sub','*' => 'mul','/' => 'sdiv');
        for my $token (split ' ',$a->{data}) {
            my $id='%'.scalar(@ops);
            if ($token=~/^\d+$/) {
                push @ops,{op=>'const',id=>$id,value=>"$token"};
            } else {
                die "invalid operator $token\n" unless $op{$token};
                die "stack underflow\n" if @stack<2;
                my ($x,$y)=splice @stack,-2;
                push @ops,{op=>$op{$token},id=>$id,args=>[$x,$y]};
            }
            push @stack,$id;
        }
        die "expected a single result\n" unless @stack==1;
        return {kind=>'ssa',data=>NeoTMG::json({ops=>\@ops,result=>$stack[0]})};
    });
    $sdk->register_pass_contract('postfix-ir',input=>[qw(text bytes)],output=>['ssa'])
        if $sdk->can('register_pass_contract');
    $sdk->register(sink=>listing=>sub {
        my ($a)=@_;
        die "listing requires SSA\n" unless $a->{kind} eq 'ssa';
        my $ir=decode_json($a->{data});
        for my $ins (@{$ir->{ops}}) {
            my $arg=$ins->{value}//join(', ',@{$ins->{args}});
            print "$ins->{id} = $ins->{op} $arg\n";
        }
        print "return $ir->{result}\n";
    });
};
