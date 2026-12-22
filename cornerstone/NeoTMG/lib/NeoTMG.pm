package NeoTMG;
use strict;
use warnings;
use TMG;
use NeoTMG::Grammar;
use NeoTMG::Codegen ();
use JSON::PP;
use File::Spec;
use Scalar::Util qw(weaken);
use File::Temp qw(tempfile);
use File::Basename qw(dirname);
use Cwd qw(abs_path);
our $VERSION='1.0';
sub read_file {
    my ($path)=@_;
    local $/;
    return <STDIN>//'' if $path eq '-';
    open my $f,'<:raw',$path or die "$path: $!\n";
    return <$f>//'';
}
sub json { JSON::PP->new->canonical->pretty->utf8->encode($_[0]) }
sub new {
    my ($class)=@_;
    my $self=bless {root=>dirname(dirname(abs_path(__FILE__)))},$class;
    $self->register(sink=>stdout=>sub { print STDOUT $_[0]{data} or die "$!\n" });
    $self->register(sink=>file=>sub {
        my ($a,$path)=@_;
        die "file sink needs a path\n" unless length($path//'');
        my ($f,$tmp)=tempfile('.neoXXXXXX',DIR=>dirname($path),UNLINK=>1);
        binmode $f;
        print $f $a->{data} or die "$tmp: $!\n";
        close $f or die "$tmp: $!\n";
        rename $tmp,$path or die "$path: $!\n";
    });
    $self->register(pass=>exec=>sub {
        my ($a,$path)=@_;
        return {%$a,data=>command($a->{data},$path),kind=>'bytes'};
    });
    my $weak=$self;
    weaken($weak);
    $self->register(pass=>tmg=>sub {
        my ($a,$path)=@_;
        return $weak->translate(read_file($path),$a->{data},full=>1,render=>1);
    });
    for my $lang (qw(lua ccamr xtl txl mull)) {
        $self->register(pass=>$lang=>sub {
            my ($a,$path)=@_;
            return {%$a,data=>$weak->script($lang,$path,$a)};
        });
    }
    $self->register(sink=>exec=>sub {
        my ($a,$path)=@_;
        print command($a->{data},$path) or die "$!\n";
    });
    NeoTMG::Codegen::install($self);
    return $self;
}
sub register {
    my ($s,$type,$name,$fn)=@_;
    die "invalid SDK registration\n" unless $type =~ /\A(?:action|pass|sink|generator|frontend|validator|parser|selector)\z/ && $name =~ /\A[\w.-]+\z/ && ref($fn) eq 'CODE';
    die "duplicate $type $name\n" if exists $s->{$type}{$name};
    $s->{$type}{$name}=$fn;
    return $s;
}
sub call {
    my ($s,$type,$name,@args)=@_;
    my $fn=$s->{$type}{$name} or die "unknown $type $name\n";
    return $fn->(@args);
}
my %plugins;
sub load {
    my ($s,$path)=@_;
    my $abs=File::Spec->rel2abs($path);
    my $plugin=$plugins{$abs}//=do $abs;
    die "$path: ".($@||$!||'expected registration callback')."\n" unless ref($plugin) eq 'CODE';
    $plugin->($s,dirname(File::Spec->rel2abs($path)));
    return $s;
}
sub load_native {
    require NeoTMG::Extensions;
    return NeoTMG::Extensions::load_native(@_);
}
sub compile { return NeoTMG::Grammar->compile(@_) }
sub translate {
    my ($s,$src,$input,%opt)=@_;
    my $parser=delete $opt{parser};
    return $s->compile($src,parser=>$parser)->run($input,%opt);
}
sub pipeline {
    my ($s,$artifact,$passes,$sink)=@_;
    for my $spec (@$passes) {
        my ($name,$arg)=split /:/,$spec,2;
        $artifact=$s->call(pass=>$name,$artifact,$arg);
        die "$name returned an invalid artifact\n" unless ref($artifact) eq 'HASH' && defined $artifact->{data} && defined $artifact->{kind};
    }
    if (defined $sink) {
        my ($name,$arg)=split /:/,$sink,2;
        $s->call(sink=>$name,$artifact,$arg);
    }
    return $artifact;
}
# Use a seekable input file so programs may produce output before consuming
# input without filling a pipe. Never interpolate shell command lines.
sub command {
    my ($in,@cmd)=@_;
    die "missing executable\n" unless length($cmd[0]//'');
    my ($f)=tempfile(UNLINK=>1);
    binmode $f;
    print $f $in or die "$!\n";
    seek($f,0,0) or die "$!\n";
    my $pid=open(my $out,'-|');
    die "fork: $!\n" unless defined $pid;
    unless ($pid) {
        open STDIN,'<&',$f or die "$!\n";
        exec {$cmd[0]} @cmd or die "$cmd[0]: $!\n";
    }
    binmode $out;
    local $/;
    my $data=<$out>//'';
    close $out or die "$cmd[0] failed (status $?)\n";
    return $data;
}
sub lua_value {
    my ($x)=@_;
    return 'nil' unless defined $x;
    return '{'.join(',',map {lua_value($_)} @$x).'}' if ref($x) eq 'ARRAY';
    return '{'.join(',',map {'['.lua_value($_).']='.lua_value($x->{$_})} sort keys %$x).'}' if ref($x) eq 'HASH';
    $x=~s/([^ -~]|["\\])/sprintf("\\%03d",ord($1))/ge;
    return '"'.$x.'"';
}
sub script {
    my ($s,$lang,$path,$a)=@_;
    if ($lang eq 'mull') {
        require NeoTMG::MuLL;
        return NeoTMG::MuLL::script($s,$path,$a);
    }
    my $src=read_file($path);
    my ($f,$tmp)=tempfile(UNLINK=>1);
    if ($lang eq 'xtl' || $lang eq 'txl') {
        my %vars=(data=>$a->{data},kind=>$a->{kind});
        if ($a->{model} && defined $a->{model}{name}) {
            $vars{module}=$a->{model}{name};
            $vars{methods}=join ' ',map {$_->{name}} @{$a->{model}{methods}};
            $vars{records}=join ' ',map {$_->{name}} @{$a->{model}{records}};
        }
        for my $k (sort keys %vars) {
            my $v=$vars{$k};
            $v=~s/([\\\[\]\$"])/\\$1/g;
            print $f "set $k \"$v\"\n";
        }
        print $f $src;
        close $f or die "$!\n";
        return command('', $ENV{NEOTMG_XTL}//'xtlsh',$tmp);
    }
    die "unknown language $lang\n" unless $lang eq 'lua' || $lang eq 'ccamr';
    my $code=join('',map {"local $_ = ".lua_value($a->{$_})."\n"} qw(data kind model));
    $code.="local function transform()\n$src\nend\n";
    if ($lang eq 'ccamr') {
        close $f;
        return command($code."return transform()\n",$ENV{NEOTMG_CCAMR}//"$s->{root}/bin/neo-ccamr");
    }
    print $f $code,"io.write(transform())\n";
    close $f or die "$!\n";
    return command('', $ENV{NEOTMG_LUA}//'lua',$tmp);
}
1;
