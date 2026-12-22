use strict;
use warnings;
use Config;
use File::Spec;
use File::Temp qw(tempdir);
use Test::More;
use Text::ParseWords qw(shellwords);

my ($bridge) = grep { -f $_ } map {
    File::Spec->catfile($_, 'auto', 'NeoTMG', 'Native', 'Native.' . $Config{dlext})
} grep { !ref } @INC;
plan skip_all => 'native XS bridge is not built' unless defined $bridge;
require NeoTMG::Native;

my $dir = tempdir(CLEANUP => 1);
my $source = File::Spec->catfile($dir, 'fixture.c');
open my $fixture, '>', $source or die "$source: $!";
print {$fixture} <<'C';
#include "neotmg_plugin.h"
#include <stdlib.h>

static size_t outstanding;
static int fail_next;

static void *tracked_allocate(void *context, size_t size)
{
    void *memory;
    (void)context;
    if (fail_next) {
        fail_next = 0;
        return NULL;
    }
    memory = malloc(size);
    if (memory)
        ++outstanding;
    return memory;
}

static void tracked_release(void *context, void *memory)
{
    (void)context;
    --outstanding;
    free(memory);
}

static int echo(void *context, const struct neotmg_call *call)
{
    const struct neotmg_bytes pieces[] = { call->data, call->arg, call->kind };
    size_t i;
    (void)context;
    for (i = 0; i < sizeof(pieces) / sizeof(pieces[0]); ++i) {
        if (pieces[i].data == NULL) {
            if (call->write(call->host_context, "?", 1) != NEOTMG_OK)
                return NEOTMG_ERROR;
        } else if (call->write(call->host_context, pieces[i].data,
                               pieces[i].size) != NEOTMG_OK) {
            return NEOTMG_ERROR;
        }
    }
    return NEOTMG_OK;
}

static int diagnostic(void *context, const struct neotmg_call *call)
{
    (void)context;
    call->write(call->host_context, "discarded", 9);
    call->error(call->host_context, "bad\0", 4);
    call->error(call->host_context, "\xff\n", 2);
    return NEOTMG_ERROR;
}

static int check_cleanup(void *context, const struct neotmg_call *call)
{
    (void)context;
    if (outstanding == 1)
        return call->write(call->host_context, "clean", 5);
    return NEOTMG_ERROR;
}

static int fail_output(void *context, const struct neotmg_call *call)
{
    (void)context;
    fail_next = 1;
    call->write(call->host_context, "x", 1);
    return NEOTMG_OK;
}

static int fail_scratch(void *context, const struct neotmg_call *call)
{
    (void)context;
    (void)call;
    fail_next = 1;
    return NEOTMG_OK;
}

static const struct neotmg_entry entries[] = {
    { NEOTMG_ROLE_PARSER, "echo", echo },
    { NEOTMG_ROLE_ACTION, "echo", diagnostic },
    { NEOTMG_ROLE_PASS, "echo", echo },
    { NEOTMG_ROLE_PASS, "fail_output", fail_output },
    { NEOTMG_ROLE_PASS, "fail_scratch", fail_scratch },
    { NEOTMG_ROLE_SELECTOR, "check", check_cleanup }
};

static const struct neotmg_plugin plugin = {
#ifdef WRONG_ABI
    NEOTMG_ABI_VERSION + 1,
#else
    NEOTMG_ABI_VERSION,
#endif
    sizeof(struct neotmg_plugin), entries, sizeof(entries) / sizeof(entries[0]),
    NULL, tracked_allocate, tracked_release
};

const struct neotmg_plugin *neotmg_plugin_v1(void)
{
    return &plugin;
}
C
close $fixture or die "$source: $!";

sub compile_fixture {
    my ($name, @flags) = @_;
    my $object = File::Spec->catfile($dir, "$name.o");
    my $library = File::Spec->catfile($dir, "$name.$Config{dlext}");
    system(shellwords($Config{cc}), shellwords($Config{cccdlflags}),
           '-ISDK', @flags, '-c', $source, '-o', $object) == 0
        or BAIL_OUT("could not compile $name native test fixture");
    system(shellwords($Config{ld}), shellwords($Config{lddlflags}),
           '-o', $library, $object) == 0
        or BAIL_OUT("could not link $name native test fixture");
    return $library;
}

my $library = compile_fixture('fixture');
my $wrong_abi = compile_fixture('wrong_abi', '-DWRONG_ABI');
my $handle = NeoTMG::Native::open($library);

is_deeply($handle->entries, [
    [parser => 'echo'], [action => 'echo'], [pass => 'echo'],
    [pass => 'fail_output'], [pass => 'fail_scratch'], [selector => 'check'],
], 'entries include role and name');
ok($handle->has(parser => 'echo'), 'registered parser exists');
ok(!$handle->has(selector => 'echo'), 'lookup does not cross roles');
ok(!$handle->has(parser => "echo\0more"), 'name lookup is length-aware');
is($handle->run(parser => 'echo', "in\0", "\xff", "type\0"),
   "in\0\xfftype\0", 'parser can append binary data, argument and kind');
is($handle->run(pass => 'echo', '', undef, ''), '?', 'absent and empty are distinct');
is($handle->run(selector => 'check', ''), 'clean', 'scratch and result were released');

eval { $handle->run(action => 'echo', '') };
is($@, "bad\0\xff\n", 'action diagnostic preserves embedded NUL and non-UTF-8 bytes');
is($handle->run(selector => 'check', ''), 'clean', 'failure releases scratch, result and error');

eval { $handle->run(pass => 'fail_output', '') };
like($@, qr/could not store result/, 'allocation failure is detected even if callback ignores it');
is($handle->run(selector => 'check', ''), 'clean', 'output allocation failure releases scratch');
is($handle->run(pass => 'fail_scratch', ''), '', 'a successful callback may emit no bytes');
eval { $handle->run(pass => 'echo', '') };
like($@, qr/failed for input scratch/, 'scratch allocation failure is reported');
is($handle->run(selector => 'check', ''), 'clean', 'scratch allocation failure leaves no buffers');

eval { $handle->run(selector => 'echo', '') };
like($@, qr/Unknown NeoTMG native role\/name/, 'unknown role/name throws');
eval { NeoTMG::Native::open("$library\0.suffix") };
like($@, qr/Invalid NeoTMG native plugin path/, 'loader rejects embedded NUL in paths');
eval { NeoTMG::Native::open($bridge) };
like($@, qr/missing neotmg_plugin_v1/, 'missing plugin symbol is reported');
eval { NeoTMG::Native::open($wrong_abi) };
like($@, qr/unsupported native plugin ABI version/, 'incompatible ABI is rejected');

SKIP: {
    skip 'Perl does not support interpreter threads', 2 unless $Config{useithreads};
    require threads;
    my $child = threads->create(sub {
        eval { $handle->entries };
        return $@;
    });
    like($child->join, qr/Invalid NeoTMG native handle/, 'cloned interpreter cannot use parent handle');
    is($handle->run(selector => 'check', ''), 'clean', 'cloning does not invalidate parent handle');
}

done_testing;
