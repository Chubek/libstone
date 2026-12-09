/* main.c -- command-line driver for aurock. */
#define _POSIX_C_SOURCE 200809L
#include "aurocks.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void usage(FILE *out) {
    fprintf(out,
        "usage: aurock [options] grammar.g\n"
        "  -o FILE             write m4 (or the expanded profile) to FILE\n"
        "  -P PROFILE          run m4 with profiles/PROFILE.m4\n"
        "  -I DIR              profile directory (default: profiles)\n"
        "  --dump-grammar      print the resolved grammar and exit\n"
        "  --dump-tables       print LR and DFA table sizes\n"
        "  -v, --verbose       report automaton statistics\n"
        "  --version           print the version\n"
        "  -h, --help          show this help\n"
        "\n"
        "Without -P, the output is the language-neutral m4 data file.\n"
        "With -P, Aurocks invokes m4 and writes the target parser.\n");
}

static char *shell_quote(const char *s) {
    Str out;
    str_init(&out);
    str_push(&out, '\'');
    for (const char *p = s; *p; ++p) {
        if (*p == '\'') str_append_cstr(&out, "'\\''");
        else str_push(&out, *p);
    }
    str_push(&out, '\'');
    return str_take(&out);
}

int run_m4(const char *profile, const char *profile_dir,
           const char *m4_path, const char *out_path) {
    Str pp;
    str_init(&pp);
    str_append_cstr(&pp, profile_dir ? profile_dir : "profiles");
    str_push(&pp, '/');
    str_append_cstr(&pp, profile);
    str_append_cstr(&pp, ".m4");
    char *ppath = str_take(&pp);
    if (access(ppath, R_OK) != 0) {
        fprintf(stderr, "aurock: cannot read profile '%s': %s\n",
                ppath, strerror(errno));
        free(ppath);
        return 1;
    }

    char *qprofile = shell_quote(ppath);
    char *qm4 = shell_quote(m4_path);
    char *qout = out_path ? shell_quote(out_path) : NULL;
    Str cmd;
    str_init(&cmd);
    str_append_cstr(&cmd, "m4 -P ");
    str_append_cstr(&cmd, qprofile);
    str_push(&cmd, ' ');
    str_append_cstr(&cmd, qm4);
    if (qout) {
        str_append_cstr(&cmd, " > ");
        str_append_cstr(&cmd, qout);
    }
    char *cmdline = str_take(&cmd);
    int rc = system(cmdline);
    free(cmdline);
    free(qprofile);
    free(qm4);
    free(qout);
    free(ppath);
    if (rc == -1) {
        fprintf(stderr, "aurock: could not run m4\n");
        return 1;
    }
    return rc == 0 ? 0 : 1;
}

int main(int argc, char **argv) {
    const char *grammar_path = NULL;
    const char *out_path = NULL;
    const char *profile = NULL;
    const char *profile_dir = "profiles";
    int verbose = 0;
    int dump_grammar = 0;
    int dump_tables = 0;

    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            usage(stdout);
            return 0;
        } else if (strcmp(a, "--version") == 0) {
            puts("aurock 0.1");
            return 0;
        } else if (strcmp(a, "-v") == 0 || strcmp(a, "--verbose") == 0) {
            verbose = 1;
        } else if (strcmp(a, "--dump-grammar") == 0) {
            dump_grammar = 1;
        } else if (strcmp(a, "--dump-tables") == 0) {
            dump_tables = 1;
        } else if (strcmp(a, "-o") == 0) {
            if (++i >= argc) die("-o needs a file name");
            out_path = argv[i];
        } else if (strcmp(a, "-P") == 0) {
            if (++i >= argc) die("-P needs a profile name");
            profile = argv[i];
        } else if (strcmp(a, "-I") == 0) {
            if (++i >= argc) die("-I needs a directory");
            profile_dir = argv[i];
        } else if (a[0] == '-' && a[1] != '\0') {
            die("unknown option '%s' (try --help)", a);
        } else if (!grammar_path) {
            grammar_path = a;
        } else {
            die("more than one grammar file given");
        }
    }
    if (!grammar_path) {
        usage(stderr);
        return 2;
    }

    Grammar *g = grammar_parse(grammar_path);
    if (dump_grammar) grammar_dump(g, stdout);

    DfaSet *d = dfa_new();
    for (int i = 0; i < g->nterms; ++i) {
        char err[256];
        int rc = dfa_add_terminal(d, g->terms[i].pattern.data,
                                  g->terms[i].pattern.len, err, sizeof err);
        if (rc < 0) {
            die("%s: terminal %s: %s", grammar_path, g->terms[i].name, err);
        }
    }
    LrTables *t = lr_build(g, verbose);

    if (dump_tables) {
        printf("states   %d\n", t->nstates);
        printf("terms    %d\n", t->nterms);
        printf("nonterms %d\n", t->nnts);
        printf("dfa states %d\n", d->nstates);
        printf("dfa edges  %d\n", d->nedges);
        printf("actions    %d\n", t->nactions);
        printf("conflicts  %d\n", t->conflicts);
        printf("accept state %d\n", t->accept_state);
    }

    int rc = 0;
    if (profile) {
        char tmp[] = "/tmp/aurock-XXXXXX";
        int fd = mkstemp(tmp);
        if (fd < 0) die("cannot create temporary file");
        FILE *f = fdopen(fd, "wb");
        if (!f) die("cannot open temporary file");
        if (emit_m4(g, t, d, f) != 0) die("cannot write temporary m4 file");
        fclose(f);
        rc = run_m4(profile, profile_dir, tmp, out_path);
        unlink(tmp);
    } else {
        FILE *out = stdout;
        if (out_path) {
            out = fopen(out_path, "wb");
            if (!out) die("cannot open '%s'", out_path);
        }
        if (emit_m4(g, t, d, out) != 0) die("cannot write m4 output");
        if (out != stdout && fclose(out) != 0) die("cannot close '%s'", out_path);
    }

    lr_free(t);
    dfa_free(d);
    grammar_free(g);
    return rc;
}
