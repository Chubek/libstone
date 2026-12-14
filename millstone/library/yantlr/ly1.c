#define MULIB_IMPL_ARENA
#define MULIB_IMPL_JSON
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_PEG
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_YANTLR
#define MULIB_IMPL_YANTLR_STDLIB
#include "mulib-yantlr-stdlib.h"

#define MULIB_IMPL_YANTLR_MUNE
#include "mulib-yantlr-mune.h"

static int evaluate(mulib_mune_state_t *state, const char *path, const char *selected) {
  mulib_ly1_t *bridge;
  mulib_yantlr_stdlib_t *library = mulib_yantlr_stdlib_create(NULL);
  mulib_yantlr_module_t *module;
  mulib_yantlr_run_t *run;
  mulib_yantlr_error_t error;
  const mulib_yantlr_binding_t *bindings;
  size_t count, i;
  int success, found = 0;
  if (!library) { fputs("cannot allocate standard library\n", stderr); return 1; }
  module = mulib_yantlr_load(path, NULL, &error);
  if (!module) {
    fprintf(stderr, "%zu:%zu: %s\n", error.line, error.column, error.message);
    mulib_yantlr_stdlib_destroy(library); return 1;
  }
  bindings = mulib_yantlr_stdlib_bindings(library, &count);
  bridge = mulib_ly1_create(state, bindings, count);
  if (!bridge) {
    fprintf(stderr,"invalid or duplicate ly1 service\n");
    mulib_yantlr_module_destroy(module);
    mulib_yantlr_stdlib_destroy(library);
    return 1;
  }
  bindings = mulib_ly1_bindings(bridge, &count);
  run = mulib_yantlr_evaluate(module, bindings, count, NULL, &error);
  if (!run) fprintf(stderr, "%zu:%zu: %s\n", error.line, error.column, error.message);
  for (i = 0; i < mulib_yantlr_artifact_count(run); ++i) {
    const mulib_yantlr_artifact_t *a = mulib_yantlr_artifact(run, i);
    if (selected && strcmp(selected,a->path)) continue;
    found = 1;
    if (!selected) printf("%s (%zu bytes)\n", a->path, a->length);
    if (fwrite(a->data, 1, a->length, stdout) != a->length) break;
    if (!selected) putchar('\n');
  }
  count = mulib_yantlr_artifact_count(run);
  if (run && selected && !found) fprintf(stderr,"artifact not found: %s\n",selected);
  success = (!selected || found) && run != NULL && i == count && !ferror(stdout);
  mulib_yantlr_run_destroy(run); mulib_ly1_destroy(bridge); mulib_yantlr_module_destroy(module);
  mulib_yantlr_stdlib_destroy(library);
  return success ? 0 : 1;
}

int main(int argc, char **argv) {
  mulib_mune_error_t error = {0};
  mulib_mune_result_t *result = NULL;
  mulib_mune_state_t *state;
  int rc = 1;
  if (argc != 3 && argc != 4) { fprintf(stderr,"usage: ly1 services.lua module.y1 [artifact]\n"); return 1; }
  state = mulib_mune_state_create(NULL);
  if (!state) return 1;
  if (mulib_mune_run_file(state,argv[1],&result,&error))
    fprintf(stderr,"%s\n",error.message ? error.message : "cannot load Lua services");
  else rc = evaluate(state,argv[2],argc==4?argv[3]:NULL);
  mulib_mune_result_destroy(result);
  mulib_mune_state_destroy(state);
  return rc;
}
