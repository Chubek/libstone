package NeoTMG::Codegen;
use strict;
use warnings;
use File::Spec;
use File::Temp ();
use JSON::PP qw(decode_json);
use Scalar::Util qw(weaken);

sub install {
    my ($sdk)=@_;
    my $root=$sdk->{root};
    $sdk->register(selector=>'x86-64'=>sub {
        my ($artifact,$arg)=@_;
        die "the x86-64 selector takes no argument\n" if defined $arg;
        my $bridge=$ENV{NEOTMG_CODEGEN};
        unless (defined $bridge) {
            $bridge="$root/build/neo-codegen";
            die "LibDSL codegen bridge not found at $bridge; run make codegen\n" unless -x $bridge;
        }
        return {kind=>'assembly',data=>NeoTMG::command(ssa_text($artifact),$bridge)};
    });

    my $weak=$sdk;
    weaken($weak);
    my $select=sub {
        my ($artifact,$spec)=@_;
        my ($name,$arg)=split /:/,($spec//'x86-64'),2;
        die "missing instruction selector name\n" unless length($name//'');
        return $weak->call(selector=>$name,$artifact,$arg);
    };
    $sdk->register(pass=>select=>$select);
    $sdk->register(pass=>assemble=>sub {
        my ($artifact,$arg)=@_;
        die "assemble takes no argument\n" if defined $arg;
        return assemble($artifact);
    });
    $sdk->register(pass=>native=>sub { return assemble($select->(@_)) });
}

# Keep the bridge protocol textual and unambiguous: every interpolated token
# comes from this small whitelist, including SSA names and integer literals.
sub ssa_text {
    my ($artifact)=@_;
    die "x86-64 selection requires an SSA artifact\n"
        unless ref($artifact) eq 'HASH' && ($artifact->{kind}//'') eq 'ssa' && defined $artifact->{data};
    my $ir=eval { decode_json($artifact->{data}) };
    die "invalid SSA artifact: $@" if $@;
    die "SSA artifact requires an operations array and result\n"
        unless ref($ir) eq 'HASH' && ref($ir->{ops}) eq 'ARRAY' && ssa_id($ir->{result});
    my @lines;
    for my $ins (@{$ir->{ops}}) {
        die "invalid SSA instruction\n"
            unless ref($ins) eq 'HASH' && ssa_id($ins->{id}) && defined($ins->{op}) && !ref($ins->{op});
        my ($id,$op)=@{$ins}{qw(id op)};
        if ($op eq 'const') {
            my $value=$ins->{value};
            die "invalid SSA constant for $id\n"
                unless defined($value) && !ref($value) && $value=~/\A-?[0-9]+\z/;
            push @lines,"$id = const $value\n";
        } elsif ($op=~/\A(?:add|sub|mul|sdiv)\z/) {
            my $args=$ins->{args};
            die "invalid SSA operands for $id\n"
                unless ref($args) eq 'ARRAY' && @$args==2 && ssa_id($args->[0]) && ssa_id($args->[1]);
            push @lines,"$id = $op $args->[0], $args->[1]\n";
        } else {
            die "unsupported SSA operation $op\n";
        }
    }
    return join('',@lines,"return $ir->{result}\n");
}

sub ssa_id { defined($_[0]) && !ref($_[0]) && $_[0]=~/\A%[0-9]+\z/ }

sub assemble {
    my ($artifact)=@_;
    die "assemble requires an assembly artifact\n"
        unless ref($artifact) eq 'HASH' && ($artifact->{kind}//'') eq 'assembly' && defined $artifact->{data};
    my $dir=File::Temp->newdir('neotmg-XXXXXXXX',TMPDIR=>1);
    my $path=File::Spec->catfile($dir->dirname,'output.o');
    NeoTMG::command($artifact->{data},$ENV{NEOTMG_CC}//'cc','-x','assembler','-c','-o',$path,'-');
    my $object=NeoTMG::read_file($path);
    die "assembler returned an empty object\n" unless length $object;
    return {kind=>'object',data=>$object};
}

1;
