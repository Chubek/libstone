package NeoTMG::Extensions;
use strict;
use warnings;
use Carp qw(croak);
use JSON::PP qw(encode_json);
use Scalar::Util qw(weaken);
use NeoTMG::ActionProtocol ();

sub load_native {
    my ($sdk,$path)=@_;
    eval { require NeoTMG::Native; 1 }
        or croak "NeoTMG native loader unavailable (run make native): $@";
    my $plugin=NeoTMG::Native::open($path);
    my $entries=$plugin->entries;

    # Check every name before changing the registry so a failed load can be
    # retried and does not leave any callbacks holding the plugin open.
    for my $entry (@$entries) {
        my ($role,$name)=@$entry;
        croak "$path: invalid native $role name '$name'" unless $name=~/\A[\w.-]+\z/;
        croak "duplicate $role $name" if exists $sdk->{$role}{$name};
    }

    for my $entry (@$entries) {
        my ($role,$name)=@$entry;
        $sdk->register($role,$name,adapter($plugin,$role,$name));
    }
    return $sdk;
}

# Script action factories share the request/reply codec with native ABI v2.
# The weak SDK reference avoids a cycle through the registry.
sub script_action {
    my ($sdk,$lang,$path,$structured)=@_;
    weaken($sdk);
    return sub {
        my ($ctx,@args)=@_;
        die "NeoTMG SDK instance has expired\n" unless $sdk;
        if ($structured) {
            my $view=NeoTMG::ActionProtocol::request($ctx,@args);
            my $wire=$sdk->script($lang,$path,{kind=>'action-v2',model=>$view,data=>$view->{word}});
            return NeoTMG::ActionProtocol::reply($ctx,$wire);
        }
        my $view={word=>$ctx->{word},args=>\@args,remaining=>substr($ctx->{input},$ctx->{pos})};
        my $result=$sdk->script($lang,$path,{kind=>'action',model=>$view,data=>$view->{word}});
        return undef if $result eq 'fail';
        return {text=>$result};
    };
}

sub adapter {
    my ($plugin,$role,$name)=@_;
    if ($role eq 'parser') {
        return sub {
            my ($grammar,$input,$options)=@_;
            # The parser role has no input artifact kind. Use this span for
            # the standard parser options; grammar and input stay raw bytes.
            my %options;
            for my $key (qw(start steps full render trace)) {
                $options{$key}=$options->{$key} if defined $options->{$key};
            }
            my $data=$plugin->run($role,$name,$grammar,$input,encode_json(\%options));
            return {kind=>'text',data=>$data};
        };
    }
    if ($role eq 'action') {
        return sub {
            my ($ctx,@args)=@_;
            if ($plugin->abi_version >= 2) {
                my $view=NeoTMG::ActionProtocol::request($ctx,@args);
                my $arg=NeoTMG::ActionProtocol::encode_object($view);
                my $wire=$plugin->run($role,$name,$view->{word},$arg,'action-v2');
                return NeoTMG::ActionProtocol::reply($ctx,$wire);
            }
            my $arg=encode_json({args=>\@args,remaining=>substr($ctx->{input},$ctx->{pos})});
            my $text=$plugin->run($role,$name,$ctx->{word},$arg,'action');
            return undef if $text eq 'fail';
            return {text=>$text};
        };
    }
    if ($role eq 'selector') {
        return sub {
            my ($artifact,$arg)=@_;
            my $data=$plugin->run($role,$name,$artifact->{data},$arg,$artifact->{kind});
            return {kind=>'assembly',data=>$data};
        };
    }
    if ($role eq 'frontend') {
        return sub {
            my $wire=$plugin->run($role,$name,$_[0],undef,'source');
            return NeoTMG::ActionProtocol::decode_object($wire,'native frontend');
        };
    }
    if ($role eq 'validator' || $role eq 'generator') {
        return sub {
            my $wire=$plugin->run($role,$name,NeoTMG::ActionProtocol::encode_object($_[0]),undef,'model');
            if ($role eq 'validator') {
                die "native validator returned unexpected data\n" if length $wire;
                return $_[0];
            }
            my $a=NeoTMG::ActionProtocol::decode_object($wire,'native generator');
            for my $field (qw(kind data)) {
                $a->{$field}=NeoTMG::ActionProtocol::_string($a->{$field},$field);
            }
            return $a;
        };
    }
    if ($role eq 'sink') {
        return sub {
            my ($artifact,$arg)=@_;
            my $wire=$plugin->run($role,$name,$artifact->{data},$arg,$artifact->{kind});
            die "native sink returned unexpected data\n" if length $wire;
            return;
        };
    }
    return sub {
        my ($artifact,$arg)=@_;
        my $data=$plugin->run($role,$name,$artifact->{data},$arg,$artifact->{kind});
        my %result=(%$artifact,data=>$data);
        delete $result{model};
        return \%result;
    };
}

1;
