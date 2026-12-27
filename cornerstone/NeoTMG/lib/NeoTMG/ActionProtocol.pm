package NeoTMG::ActionProtocol;
use strict;
use warnings;
use JSON::PP ();
use B qw(svref_2object SVp_POK);
use bytes ();
use POSIX qw(isfinite);

# Version 2 uses JSON objects, with strings representing octets (0..255).
# This convention keeps scanner offsets identical on every extension bridge.
our $VERSION = '2.0';
my $MAX_MESSAGE = 16 * 1024 * 1024;
my $MAX_DEPTH = 128;

sub _json { JSON::PP->new->utf8->canonical->max_depth($MAX_DEPTH)->max_size($MAX_MESSAGE) }
sub _string {
    my ($v,$field)=@_;
    die "action-v2: $field must be a byte string\n"
        unless defined($v) && !ref($v) && (svref_2object(\$v)->FLAGS & SVp_POK);
    utf8::downgrade($v,1) or die "action-v2: $field contains a non-byte character\n";
    return $v;
}
sub _tree {
    my ($v,$depth)=@_;
    die "action-v2: state nesting limit\n" if $depth>$MAX_DEPTH;
    return undef unless defined $v;
    return $v if JSON::PP::is_bool($v);
    if (ref($v) eq 'HASH') {
        my %r;
        for my $k (keys %$v) {
            my $key=_string($k,'state key');
            $r{$key}=_tree($v->{$k},$depth+1);
        }
        return \%r;
    }
    return [map { _tree($_,$depth+1) } @$v] if ref($v) eq 'ARRAY';
    die "action-v2: unsupported state reference\n" if ref($v);
    return _string($v,'state value') if svref_2object(\$v)->FLAGS & SVp_POK;
    die "action-v2: nonfinite or out-of-range model number\n"
        unless isfinite($v) && abs($v)<=9007199254740991;
    return $v;
}
# Typed Lua representation for action-v2 only; legacy Lua callbacks keep
# their originally documented string-valued model convention. JSON null
# maps to Lua nil, so model_json is the exact transport representation.
sub lua_value {
    my ($v)=@_;
    return 'nil' unless defined $v;
    return $v?'true':'false' if JSON::PP::is_bool($v);
    return '{'.join(',',map { lua_value($_) } @$v).'}' if ref($v) eq 'ARRAY';
    return '{'.join(',',map {'['.lua_value($_).']='.lua_value($v->{$_})} sort keys %$v).'}'
        if ref($v) eq 'HASH';
    die "action-v2: unsupported Lua model reference\n" if ref($v);
    if (!(svref_2object(\$v)->FLAGS & SVp_POK)) {
        die "action-v2: nonfinite or out-of-range Lua number\n"
            unless isfinite($v) && abs($v)<=9007199254740991;
        return sprintf('%.17g',$v);
    }
    $v=_string($v,'Lua model string');
    $v=~s/([^ -~]|["\\])/sprintf("\\%03d",ord($1))/ge;
    return '"'.$v.'"';
}
sub decode_object {
    my ($wire,$what)=@_;
    die "$what: reply exceeds message limit\n" if bytes::length($wire)>$MAX_MESSAGE;
    my $value=eval { _json()->decode($wire) };
    die "$what: invalid JSON reply: $@" if $@;
    die "$what: expected JSON object\n" unless ref($value) eq 'HASH';
    return $value;
}
sub encode_object {
    my ($obj)=@_;
    my $wire=_json()->encode($obj);
    die "action-v2: request exceeds message limit\n" if bytes::length($wire)>$MAX_MESSAGE;
    return $wire;
}
sub request {
    my ($ctx,@args)=@_;
    my $word=_string($ctx->{word},'word');
    my $remaining=substr($ctx->{input},$ctx->{pos});
    # Round-trip through JSON first: this detects cycles, blessed values,
    # non-serializable Perl state, and produces an isolated snapshot.
    return _tree(decode_object(encode_object({
        version=>2, word=>$word, remaining=>$remaining, pos=>0+$ctx->{pos},
        args=>\@args, state=>$ctx->{state},
    }),'action-v2 request'),0);
}
sub reply {
    my ($ctx,$wire)=@_;
    my $r=decode_object($wire,'action-v2');
    my %allowed=map {$_=>1} qw(ok consume word text state diagnostics error);
    for my $key (keys %$r) {
        die "action-v2: unknown reply field '$key'\n" unless $allowed{$key};
    }
    die "action-v2: ok must be boolean\n" unless JSON::PP::is_bool($r->{ok});
    if (!$r->{ok}) {
        for my $key (keys %$r) {
            die "action-v2: rejected reply cannot contain '$key'\n"
                unless $key eq 'ok' || $key eq 'error';
        }
        die "action-v2: "._string($r->{error},'error')."\n" if exists $r->{error};
        return undef;
    }
    die "action-v2: successful reply cannot contain error\n" if exists $r->{error};
    my %reply;
    if (exists $r->{consume}) {
        my $n=$r->{consume};
        die "action-v2: consume must be a nonnegative integer within remaining input\n"
            unless defined($n) && !ref($n) && !(svref_2object(\$n)->FLAGS & SVp_POK)
                && $n=~/\A[0-9]+\z/ && $n<=length($ctx->{input})-$ctx->{pos};
        $reply{consume}=0+$n;
    }
    for my $key (qw(word text)) {
        $reply{$key}=_string($r->{$key},$key) if exists $r->{$key};
    }
    if (exists $r->{diagnostics}) {
        die "action-v2: diagnostics must be an array\n" unless ref($r->{diagnostics}) eq 'ARRAY';
        $reply{diagnostics}=[map {_string($_,'diagnostic')} @{$r->{diagnostics}}];
    }
    # Commit only after every field has been validated.
    if (exists $r->{state}) {
        die "action-v2: state must be an object\n" unless ref($r->{state}) eq 'HASH';
        my $state=_tree($r->{state},0);
        %{$ctx->{state}}=%$state;
    }
    return \%reply;
}
1;
