#include <archcompute/compute.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef ARCHCOMPUTE_LIBEVT
#include <libevt/evt.h>
#endif

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "line %d: %s (%s)\n", __LINE__, #condition, ac_last_error()); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static const char source[] = "computeir 1\ninput a u32 3\nlet b add a a\noutput b\n";

struct fixture {
    ac_engine *engine;
    ac_program *program;
    ac_plan *plan;
    unsigned calls, releases;
};

static int execute(void *user, ac_type type, ac_op op, size_t count,
    const uint32_t *a, const uint32_t *b, uint32_t *out, char *error, size_t error_cap) {
    struct fixture *fixture = user;
    ++fixture->calls;
    if (type != AC_U32 || op != AC_ADD || a[0] == UINT32_MAX) {
        snprintf(error, error_cap, "test provider failure");
        return -1;
    }
    for (size_t i = 0; i < count; ++i) out[i] = a[i] + b[i];
    return 0;
}

static void release(void *user) {
    struct fixture *fixture = user;
    ++fixture->releases;
}

static void setup(const ac_api *api, struct fixture *fixture) {
    fixture->engine = api->create();
    CHECK(fixture->engine);
    ac_provider provider = {
        sizeof(provider), AC_ABI_VERSION,
        {sizeof(ac_resource), AC_ABI_VERSION, "dag.c", "dag.c", "C DAG provider",
         AC_VIRTUAL, AC_SIMULATED, AC_TYPE_BIT(AC_U32), AC_OP_BIT(AC_ADD),
         4096, 100, 10, 1, 0},
        fixture, execute, release
    };
    CHECK(api->register_provider(fixture->engine, &provider) == 0);
    fixture->program = api->parse(source, sizeof(source) - 1);
    CHECK(fixture->program);
    fixture->plan = api->plan(fixture->engine, fixture->program, NULL);
    CHECK(fixture->plan);
}

static void teardown(const ac_api *api, const struct fixture *fixture) {
    api->free_plan(fixture->plan);
    api->free_program(fixture->program);
    api->destroy(fixture->engine);
}

static ac_dag_job *submit(const ac_api *api, ac_dag_loop *loop, const struct fixture *fixture,
    const uint32_t *words) {
    ac_binding binding = {"a", words, 3};
    return api->submit_dag(fixture->engine, loop, fixture->program, fixture->plan, &binding, 1, NULL);
}

static void pump(const ac_api *api, ac_dag_loop *loop, const ac_dag_job *job) {
    int status;
    while ((status = api->dag_job_poll(job)) == AC_DAG_PENDING)
        CHECK(api->dag_loop_pump(loop, 1) == 0);
    CHECK(status == AC_DAG_READY);
}

static void successful_and_cancelled(const ac_api *api) {
    ac_dag_loop *loop = api->dag_loop_create(1, 2);
    CHECK(loop);
    struct fixture fixture = {0};
    setup(api, &fixture);
    uint32_t words[] = {7, 0x80000000u, 42};
    ac_dag_job *job = submit(api, loop, &fixture, words);
    CHECK(job);
    CHECK(api->submit_dag(fixture.engine, loop, fixture.program, fixture.plan, NULL, 0, NULL) == NULL);
    CHECK(strstr(api->error(), "missing"));
    ac_dag_job *cancelled = submit(api, loop, &fixture, words);
    CHECK(cancelled);
    CHECK(submit(api, loop, &fixture, words) == NULL);
    CHECK(strstr(api->error(), "budget"));
    CHECK(api->dag_job_cancel(cancelled) == 0);
    words[0] = 123;
    teardown(api, &fixture);
    CHECK(fixture.calls == 0 && fixture.releases == 0);

    ac_result *result = NULL;
    CHECK(api->dag_job_take_result(job, &result) == AC_DAG_PENDING && !result);
    CHECK(api->dag_loop_free(loop) != 0 && strstr(api->error(), "pending"));
    CHECK(api->dag_loop_pump(loop, -1) != 0);
    CHECK(api->dag_loop_pump(loop, 0) == 0);
    pump(api, loop, job);
    pump(api, loop, cancelled);

    CHECK(api->dag_job_take_result(job, NULL) == -1);
    CHECK(api->dag_job_take_result(job, &result) == AC_DAG_READY && result);
    ac_result *unused = result;
    CHECK(api->dag_job_take_result(job, &unused) == -1 && unused == NULL);
    CHECK(strstr(api->error(), "consumed"));
    CHECK(api->dag_job_take_result(cancelled, &unused) == AC_DAG_CANCELLED && unused == NULL);
    CHECK(api->dag_job_free(job) == 0 && api->dag_job_free(cancelled) == 0);
    CHECK(api->dag_loop_free(loop) == 0);
    CHECK(fixture.calls == 1 && fixture.releases == 1);
    CHECK(api->result_count(result) == 1 && strcmp(api->result_name(result, 0), "b") == 0);
    size_t count;
    ac_type type;
    const uint32_t *out = api->result_words(result, 0, &count, &type);
    CHECK(out && count == 3 && type == AC_U32 && out[0] == 14 && out[1] == 0 && out[2] == 84);
    CHECK(api->sample_count(result) == 1);
    api->free_result(result);
}

static void failed_and_abandoned(const ac_api *api) {
    CHECK(api->dag_loop_create(65, 0) == NULL);
    ac_dag_loop *loop = api->dag_loop_create(1, 0);
    CHECK(loop);
    struct fixture fixture = {0};
    setup(api, &fixture);
    uint32_t words[] = {UINT32_MAX, 0, 0};
    ac_dag_job *failed = submit(api, loop, &fixture, words);
    CHECK(failed);
    ac_dag_job *abandoned = submit(api, loop, &fixture, words);
    CHECK(abandoned && api->dag_job_free(abandoned) == 0);
    teardown(api, &fixture);
    CHECK(api->dag_loop_free(loop) != 0);
    pump(api, loop, failed);
    ac_result *result = NULL;
    CHECK(api->dag_job_take_result(failed, &result) == -1 && result == NULL);
    CHECK(strstr(api->error(), "test provider failure"));
    CHECK(api->dag_job_free(failed) == 0);
    CHECK(api->dag_loop_free(loop) == 0);
    CHECK(fixture.calls == 1 && fixture.releases == 1);
}

#ifdef ARCHCOMPUTE_LIBEVT
static void caller_owned_loop(const ac_api *api) {
    struct fixture fixture = {0};
    setup(api, &fixture);
    uint32_t words[] = {7, 8, 9};
    evt_loop *loop = NULL;
    evt_options options = evt_default_options(EVT_NATIVE);
    options.worker_count = 0;
    CHECK(evt_loop_new_ex(&options, &loop) == EVT_OK);
    CHECK(!submit(api, loop, &fixture, words) && strstr(api->error(), "requires a native LibEvt loop with workers"));
    CHECK(evt_loop_free(loop) == EVT_OK);

    options.worker_count = 1;
    CHECK(evt_loop_new_ex(&options, &loop) == EVT_OK);
    ac_dag_job *job = submit(api, loop, &fixture, words);
    CHECK(job);
    teardown(api, &fixture);
    CHECK(evt_run(loop, EVT_RUN_DEFAULT) == EVT_OK);
    CHECK(evt_loop_free(loop) == EVT_OK);
    ac_result *result = NULL;
    CHECK(api->dag_job_take_result(job, &result) == AC_DAG_READY && result);
    api->free_result(result);
    CHECK(api->dag_job_free(job) == 0);
    CHECK(fixture.calls == 1 && fixture.releases == 1);
}
#endif

int main(int argc, char **argv) {
    CHECK(argc == 2);
    const ac_api *api = ac_get_api(AC_ABI_VERSION);
    CHECK(api && api->struct_size >= offsetof(ac_api, dag_job_free) + sizeof(api->dag_job_free));
    CHECK(api->dag_available == ac_dag_available && api->submit_dag == ac_engine_submit_dag);
    CHECK(api->dag_available() == atoi(argv[1]));
    if (api->dag_available()) {
        successful_and_cancelled(api);
        failed_and_abandoned(api);
#ifdef ARCHCOMPUTE_LIBEVT
        caller_owned_loop(api);
#endif
        puts("C DAG ABI completion, cancellation, ownership and failure passed");
    } else {
        CHECK(!api->dag_loop_create(0, 0) && strstr(api->error(), "not built"));
        CHECK(!api->submit_dag(NULL, NULL, NULL, NULL, NULL, 0, NULL) && strstr(api->error(), "not built"));
        CHECK(api->dag_loop_pump(NULL, 0) == -1 && strstr(api->error(), "not built"));
        CHECK(api->dag_loop_free(NULL) == 0 && api->dag_job_free(NULL) == 0);
        puts("C DAG ABI remains present without LibEvt");
    }
}
