#include "dombuild/service_internal.h"
#include <signal.h>
#include <unistd.h>

struct verification { dbld_store *store; int failed; };
static int verify(const dbld_package *row, void *arg) {
    struct verification *v = arg; dbld_package p;
    if (dbld_pool_get(v->store, row->name, row->version, &p) || dbld_pool_verify(v->store, &p)) {
        dbld_log(stderr, "integrity-error", dbld_error(v->store)); v->failed = 1;
    }
    return 0;
}
static volatile sig_atomic_t stopped;
static void stop(int sig) { (void)sig; stopped = 1; }
int dbld_pool_watch(dbld_store *s, unsigned interval, unsigned iterations) {
    if (!interval) return dbld_fail(s, "watch interval must be positive");
    struct sigaction action = {0}, old_int, old_term;
    action.sa_handler = stop; sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, &old_int); sigaction(SIGTERM, &action, &old_term); stopped = 0;
    int rc = 0;
    for (unsigned i = 0; !stopped && (!iterations || i < iterations); ++i) {
        struct verification v = {s, 0};
        if (dbld_pool_search(s, "", verify, &v) || v.failed) rc = -1;
        dbld_log(stdout, v.failed ? "pool-corrupt" : "pool-verified", s->root);
        if (iterations && i + 1 == iterations) break;
        sleep(interval);
    }
    sigaction(SIGINT, &old_int, NULL); sigaction(SIGTERM, &old_term, NULL);
    return rc ? dbld_fail(s, "pool integrity verification failed") : 0;
}
