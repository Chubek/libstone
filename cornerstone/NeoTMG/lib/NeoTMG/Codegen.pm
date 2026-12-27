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
    die "SSA artifact requires an object\n" unless ref($ir) eq 'HASH';
    my $params=exists($ir->{params}) ? ids($ir->{params}, 'function parameters') : [];
    my @lines=map {"param $_\n"} @$params;
    if (exists $ir->{blocks}) {
        die "SSA must use either blocks or ops/result, not both\n"
            if exists($ir->{ops}) || exists($ir->{result});
        die "SSA blocks must be a nonempty array\n" unless ref($ir->{blocks}) eq 'ARRAY' && @{$ir->{blocks}};
        for my $block (@{$ir->{blocks}}) {
            die "invalid SSA block\n" unless ref($block) eq 'HASH' && label($block->{label});
            my $p=exists($block->{params}) ? ids($block->{params}, 'block parameters') : [];
            push @lines, join(' ', 'block', $block->{label}, @$p)."\n";
            push @lines, instructions($block->{ops});
            my $term=$block->{term};
            die "missing SSA terminator\n" unless ref($term) eq 'HASH' && defined($term->{op}) && !ref($term->{op});
            if ($term->{op} eq 'return') {
                die "invalid return operand\n" unless ssa_id($term->{value});
                push @lines,"return $term->{value}\n";
            } elsif ($term->{op} eq 'br') {
                die "invalid branch target\n" unless label($term->{target});
                push @lines,join(' ', 'br', $term->{target}, @{ids(exists($term->{args}) ? $term->{args} : [], 'branch arguments')})."\n";
            } elsif ($term->{op} eq 'condbr') {
                die "invalid conditional branch\n" unless ssa_id($term->{cond}) && label($term->{then}) && label($term->{else});
                push @lines,join(' ', 'condbr', $term->{cond}, $term->{then},
                    @{ids(exists($term->{then_args}) ? $term->{then_args} : [], 'true edge arguments')}, '|', $term->{else},
                    @{ids(exists($term->{else_args}) ? $term->{else_args} : [], 'false edge arguments')})."\n";
            } else {
                die "unsupported SSA terminator $term->{op}\n";
            }
        }
        return join('', @lines);
    }
    die "SSA artifact requires an operations array and result\n"
        unless ref($ir->{ops}) eq 'ARRAY' && ssa_id($ir->{result});
    return join('', @lines, instructions($ir->{ops}), "return $ir->{result}\n");
}

sub instructions {
    my ($ops)=@_;
    die "SSA operations must be an array\n" unless ref($ops) eq 'ARRAY';
    my @lines;
    for my $ins (@$ops) {
        die "invalid SSA instruction\n"
            unless ref($ins) eq 'HASH' && ssa_id($ins->{id}) && defined($ins->{op}) && !ref($ins->{op});
        my ($id,$op)=@{$ins}{qw(id op)};
        if ($op eq 'const') {
            my $value=$ins->{value};
            die "invalid SSA constant for $id\n"
                unless defined($value) && !ref($value) && $value=~/\A-?[0-9]+\z/;
            push @lines,"$id = const $value\n";
        } elsif ($op=~/\A(?:add|sub|mul|sdiv|udiv|srem|urem|and|or|xor|shl|lshr|ashr|eq|ne|slt|sle|sgt|sge|ult|ule|ugt|uge|copy|neg|not)\z/) {
            my $args=ids($ins->{args}, "operands for $id");
            my $arity=($op=~/\A(?:copy|neg|not)\z/) ? 1 : 2;
            die "invalid SSA operand count for $id\n" unless @$args==$arity;
            push @lines,"$id = $op ".join(', ', @$args)."\n";
        } else {
            die "unsupported SSA operation $op\n";
        }
    }
    return @lines;
}

sub ssa_id { defined($_[0]) && !ref($_[0]) && $_[0]=~/\A%[0-9]+\z/ }
sub label { defined($_[0]) && !ref($_[0]) && $_[0]=~/\A[A-Za-z_][A-Za-z0-9_.-]*\z/ }
sub ids {
    my ($values,$what)=@_;
    die "invalid SSA $what\n" unless ref($values) eq 'ARRAY' && !grep { !ssa_id($_) } @$values;
    return $values;
}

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
