package NeoTMG;
use strict;
use warnings;
use TMG;
use NeoTMG::Grammar;
use NeoTMG::Codegen ();
use NeoTMG::MLVM ();
use NeoTMG::Artifact ();
use JSON::PP;
use File::Spec;
use Scalar::Util qw(weaken);
use File::Temp qw(tempfile);
use File::Basename qw(dirname);
use Cwd qw(abs_path);
our $VERSION='1.0';
sub read_file {
    my ($path)=@_;
    my $max=$ENV{NEOTMG_MAX_INPUT_BYTES}//64*1024*1024;
    die "invalid input byte limit\n" unless $max=~/\A[1-9][0-9]*\z/ && $max<=2**31-1;
    my $f;
    if ($path eq '-') {
        $f=\*STDIN;
        binmode $f,':raw' or die "stdin: $!\n";
    } else {
        open $f,'<:raw',$path or die "$path: $!\n";
    }
    my $data='';
    while (1) {
        my $n=read($f,my $chunk,65536);
        die "$path: $!\n" unless defined $n;
        last unless $n;
        die "$path: input byte limit exceeded\n" if length($data)+$n>$max;
        $data.=$chunk;
    }
    close $f or die "$path: $!\n" if $path ne '-';
    return $data;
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
        return {kind=>'bytes',data=>command($a->{data},$path)};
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
            my %result=(%$a,data=>$weak->script($lang,$path,$a));
            delete $result{model};
            return \%result;
        });
    }
    $self->register(sink=>exec=>sub {
        my ($a,$path)=@_;
        print command($a->{data},$path) or die "$!\n";
    });
    NeoTMG::Codegen::install($self);
    NeoTMG::MLVM::install($self);
    NeoTMG::Artifact::install($self);
    return $self;
}
sub register {
    my ($s,$type,$name,$fn)=@_;
    die "invalid SDK registration\n" unless $type =~ /\A(?:action|pass|sink|generator|frontend|validator|parser|selector|dialect_lowering)\z/ && $name =~ /\A[\w.-]+\z/ && ref($fn) eq 'CODE';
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
    my $abs=abs_path($path)//die "$path: $!\n";
    my $plugin=$plugins{$abs}//=do $abs;
    die "$path: ".($@||$!||'expected registration callback')."\n" unless ref($plugin) eq 'CODE';
    # Roll back SDK registration dictionaries if initialization throws. A
    # trusted plugin's own external side effects cannot be undone here.
    my @registries=qw(action pass sink generator frontend validator parser selector dialect_lowering
                      artifact_kinds pass_contracts mlvm_dialects);
    my %before=map {$_=>exists($s->{$_})?{%{$s->{$_}}}:undef} @registries;
    my $ok=eval {$plugin->($s,dirname($abs));1};
    unless ($ok) {
        my $error=$@;
        for my $k (@registries) {
            if (defined $before{$k}) {$s->{$k}=$before{$k}} else {delete $s->{$k}}
        }
        die $error;
    }
    return $s;
}
sub load_native {
    require NeoTMG::Extensions;
    return NeoTMG::Extensions::load_native(@_);
}
sub register_dialect { return NeoTMG::MLVM::register_dialect(@_) }
sub dialects { return NeoTMG::MLVM::dialects(@_) }
sub register_artifact_kind { return NeoTMG::Artifact::register_kind(@_) }
sub register_pass_contract { return NeoTMG::Artifact::register_contract(@_) }
sub typed_artifact { return NeoTMG::Artifact::typed(@_) }
sub compile { return NeoTMG::Grammar->compile(@_) }
sub translate {
    my ($s,$src,$input,%opt)=@_;
    my $parser=delete $opt{parser};
    my $strict=delete $opt{strict_grammar};
    return $s->compile($src,parser=>$parser,strict_grammar=>$strict)->run($input,%opt);
}
sub pipeline { return NeoTMG::Artifact::pipeline(@_) }
# Shared binary-safe process transport, bounded input/output and deadline.
sub command {
    my ($in,@cmd)=@_;
    require NeoTMG::Process;
    my $r=NeoTMG::Process::run($in,\@cmd);
    print STDERR $r->{diagnostics} if length($r->{diagnostics});
    die "$cmd[0] failed (status $r->{status})\n" if $r->{status};
    return $r->{data};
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
        if ($a->{kind} eq 'action-v2') {
            require NeoTMG::ActionProtocol;
            $vars{model_json}=NeoTMG::ActionProtocol::encode_object($a->{model});
        }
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
    my $code;
    if ($a->{kind} eq 'action-v2') {
        require NeoTMG::ActionProtocol;
        $code=join('',map {"local $_ = ".lua_value($a->{$_})."\n"} qw(data kind));
        $code.="local model = ".NeoTMG::ActionProtocol::lua_value($a->{model})."\n";
        $code.="local model_json = ".lua_value(NeoTMG::ActionProtocol::encode_object($a->{model}))."\n";
    } else {
        $code=join('',map {"local $_ = ".lua_value($a->{$_})."\n"} qw(data kind model));
    }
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
