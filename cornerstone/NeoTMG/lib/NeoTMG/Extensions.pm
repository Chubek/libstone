package NeoTMG::Extensions;
use strict;
use warnings;
use Carp qw(croak);
use JSON::PP qw(encode_json);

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
    return sub {
        my ($artifact,$arg)=@_;
        my $data=$plugin->run($role,$name,$artifact->{data},$arg,$artifact->{kind});
        my %result=(%$artifact,data=>$data);
        delete $result{model};
        return \%result;
    };
}

1;
