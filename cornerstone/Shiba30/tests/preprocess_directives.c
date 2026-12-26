#include "shiba30.h"
#include "shiba30_diag.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static sh_resource_status resolve(sh_context *ctx, const sh_resource_request *req,
                                  sh_resource *result, void *user) {
    (void)ctx;
    (void)user;
    static const char bytes[] = {42};
    if (strcmp(req->name, "foo.h") && strcmp(req->name, "defined.h") &&
        strcmp(req->name, "blob"))
        return SH_RESOURCE_MISSING;
    result->size = sizeof bytes;
    if (!req->probe) {
        result->data = bytes;
        result->filename = "foo.h";
    }
    return SH_RESOURCE_FOUND;
}

static void check(sh_context *ctx, const char *input, int success, const char *expected) {
    sh_preprocess_options options = {.no_filesystem = 1, .resolve = resolve};
    int result = sh_preprocess(ctx, input, strlen(input), "main.c", &options);
    if (result != success || (expected && (!result || !strstr(sh_source(ctx, NULL), expected)))) {
        fprintf(stderr, "input: %s\nerror: %s\noutput: %s\n", input, sh_error(ctx),
                sh_source(ctx, NULL));
        assert(0);
    }
}

int main(void) {
    sh_context *ctx = sh_new();
    assert(ctx);
    check(ctx, "#define foo other\n#if __has_include(<foo.h>) && "
               "__has_include(<defined.h>)\nYES\n#endif\n", 1, "YES");
    check(ctx, "#if __has_c_attribute(deprecated) == 202311L && "
               "__has_c_attribute(__nodiscard__) == 202311L\nYES\n#endif\n", 1, "YES");
    check(ctx, "#if 0\n#begin nonsense\n#endif\nYES\n", 1, "YES");
    check(ctx, "#if __has_embed(\"blob\" limit(0)) == 2\nYES\n#endif\n", 1, "YES");
    check(ctx, "#include L\"foo.h\"\n", 0, NULL);
    check(ctx, "#line 123 L\"name\"\n", 0, NULL);
    check(ctx, "#define café 1\n#undef caf\\u00e9\n#ifdef café\n#error bad\n#endif\nYES\n",
          1, "YES");
    check(ctx, "#line 42 \"logical.c\"\n#error stop\n", 0, NULL);
    {
        sh_diag_record diagnostic;
        assert(sh_diag_count(ctx) == 1);
        assert(sh_diag_at(ctx, 0, &diagnostic));
        assert(!strcmp(diagnostic.code, "shiba.preprocess"));
        assert(!strcmp(diagnostic.message, "#error stop"));
        assert(diagnostic.logical_file && !strcmp(diagnostic.logical_file, "logical.c"));
        assert(diagnostic.logical_line == 42 && !diagnostic.has_span);
    }
    check(ctx, "#line 7 \"warning.c\"\n#warning caution\nYES\n", 1, "YES");
    {
        sh_diag_record diagnostic;
        assert(sh_diag_count(ctx) == 1 && sh_diag_at(ctx, 0, &diagnostic));
        assert(!strcmp(diagnostic.code, "shiba.preprocess.warning"));
        assert(diagnostic.logical_file && !strcmp(diagnostic.logical_file, "warning.c"));
        assert(diagnostic.logical_line == 7 && !sh_diag_has_errors(ctx));
    }
    check(ctx, "YES\n", 1, "YES");
    assert(sh_diag_count(ctx) == 0 && !sh_diag_has_errors(ctx));
    {
        sh_diag_policy policy;
        sh_diag_record diagnostic;
        assert(sh_diag_get_policy(ctx, &policy));
        policy.warnings_as_errors = 1;
        assert(sh_diag_set_policy(ctx, &policy));
        check(ctx, "#warning promoted\n#line 9 \"later.c\"\n#error failed\n", 0, NULL);
        assert(sh_diag_count(ctx) == 2 && sh_diag_at(ctx, 1, &diagnostic));
        assert(!strcmp(diagnostic.code, "shiba.preprocess"));
        assert(diagnostic.logical_file && !strcmp(diagnostic.logical_file, "later.c"));
        assert(diagnostic.logical_line == 9);
    }
    sh_free(ctx);
    return 0;
}
