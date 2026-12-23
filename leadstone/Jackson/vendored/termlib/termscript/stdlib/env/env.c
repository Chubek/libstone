/* Process environment bridge. Returned strings are owned copies; mutations
 * require external serialization with all host environment access. */
#define _POSIX_C_SOURCE 200809L
#include "env.h"
#include "common/ts_std_common.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
extern char **environ;

static TS_Status
env_call (TS_VM *vm, void *ud, const TS_Value *argv, size_t argc,
          TS_Value *ret, TS_Error *error)
{
  const char *op = ud, *key = NULL, *value = NULL;
  size_t lo = 1, hi = 1;
  if (!strcmp (op, "get")) hi = 2;
  if (!strcmp (op, "set")) lo = hi = 2;
  if (!strcmp (op, "home") || !strcmp (op, "pid")) lo = hi = 0;
  if (!strcmp (op, "list")) lo = 0;
  TS_Status status = ts_std_argc (vm, argc, lo, hi, error, op);
  if (status != TS_OK) return status;
  if (argc && (status = ts_std_str (&argv[0], &key, error, op)) != TS_OK)
    return status;
  if (argc > 1 && (status = ts_std_str (&argv[1], &value, error, op)) != TS_OK)
    return status;
  if (!strcmp (op, "pid")) {
    ts_std_ret_int (ret, getpid ());
    return TS_OK;
  }
  if (!strcmp (op, "list")) {
    ts_sbuf_t buffer;
    ts_sbuf_init (&buffer);
    for (char **p = environ; p && *p; ++p) {
      if ((p != environ && ts_sbuf_str (&buffer, key ? key : "\n")) ||
          ts_sbuf_str (&buffer, *p)) {
        ts_sbuf_free (&buffer);
        return ts_std_oom (error);
      }
    }
    return ts_std_ret_sbuf (ret, &buffer, error);
  }
  if (!strcmp (op, "home")) key = "HOME";
  if (!key || !*key || strchr (key, '='))
    return ts_std_inval (error, "environment key must be nonempty and contain no '='");
  if (!strcmp (op, "set") || !strcmp (op, "unset")) {
    int rc = !strcmp (op, "set") ? setenv (key, value, 1) : unsetenv (key);
    ts_std_ret_bool (ret, rc == 0);
    return TS_OK;
  }
  const char *found = getenv (key);
  if (!strcmp (op, "has")) {
    ts_std_ret_bool (ret, found != NULL);
    return TS_OK;
  }
  if (!found) found = value;
  if (found) return ts_std_ret_str (ret, found, error);
  ts_std_ret_nil (ret);
  return TS_OK;
}
static const TS_FuncDef functions[] = {
  {"get", env_call, "get"}, {"set", env_call, "set"},
  {"unset", env_call, "unset"}, {"has", env_call, "has"},
  {"list", env_call, "list"}, {"home", env_call, "home"},
  {"pid", env_call, "pid"}, {NULL, NULL, NULL}
};
const TS_Module ts_std_env_module = {"std.env", functions};
