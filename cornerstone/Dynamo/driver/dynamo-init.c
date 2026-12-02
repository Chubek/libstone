/*
 * dynamo-init.c — C11 wrapper for `dynamo init`.
 *
 * Boundary (kept explicit, per docs/03-defining-an-ir.md section 3.2):
 *
 *   dynamo-init  --exports-env-vars-->  scaffold script (any language,
 *                                        executed through its shebang)
 *                <--key=value lines--   (IPC over the script's stdout)
 *
 * The wrapper parses arguments, exports the initialisation context as
 * environment variables, spawns the optional scaffold script through its
 * shebang (execve directly; the kernel interprets the shebang), collects
 * `key = value` lines the script prints on stdout, and writes the resulting
 * Dynamo.toml. No host behaviour is embedded here beyond that contract.
 *
 * POSIX interfaces (fork/exec, pipes) are used for process creation; the
 * language level is C11. Build with driver/build.sh.
 *
 * Environment variables exported to the scaffold script:
 *   DYNAMO_PROJECT_DIR    absolute path of the target directory
 *   DYNAMO_SCHEMA_VERSION "dynamo.ir/v1"
 *   DYNAMO_IR_NAME        project name (default "newir")
 *   DYNAMO_IR_KIND        IR kind (default "linear")
 *   DYNAMO_IR_VERSION     project version (default "0.1.0")
 *   DYNAMO_IR_DESCRIPTION one-line description
 *
 * IPC contract (script stdout, one per line, "key = value"):
 *   name, version, description,
 *   ir.kind, ir.profile,
 *   abi.header, abi.binding,
 *   control_plane.entry, control_plane.serialisation (comma-separated),
 *   data_plane.schemas, data_plane.documents, data_plane.homoiconic,
 *   facets.analysis, facets.rewrite, facets.proof, facets.synthesis
 *       (comma-separated),
 *   benchmark.enabled ("true"/"false"), benchmark.profile
 * Unrecognised keys produce a warning on stderr and are ignored. A nonzero
 * scaffold exit status aborts initialisation without writing the file.
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#define SCHEMA_VERSION "dynamo.ir/v1"
#define FILENAME       "Dynamo.toml"

static char opt_dir[1024]        = ".";
static char opt_script[1024]     = "";
static char opt_name[128]        = "newir";
static char opt_kind[128]        = "linear";
static char opt_version[64]      = "0.1.0";
static char opt_description[512] = "A new Dynamo IR project";

/* Collected template values (defaults filled in main before the IPC step). */
static char v_profile[256];
static char v_header[256];
static char v_binding[256]      = "tourchstone/xbind";
static char v_entry[256];
static char v_serial[256]       = "sexp, json, yaml";
static char v_schemas[256]      = "contracts/*.schema.json";
static char v_documents[256]    = "contracts/*";
static char v_homo[256]         = "";
static char v_fa[1024];
static char v_fr[1024]          = "";
static char v_fp[1024]          = "";
static char v_fs[1024]          = "";
static int  v_bench_enabled     = 0;
static char v_bench_profile[64] = "dynamo";

static void die(const char *msg)
{
    fprintf(stderr, "dynamo-init: error: %s\n", msg);
    exit(1);
}

static void trim(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' ||
                     s[n - 1] == '\r' || s[n - 1] == '\n'))
        s[--n] = '\0';
    size_t i = 0;
    while (s[i] == ' ' || s[i] == '\t')
        i++;
    if (i > 0)
        memmove(s, s + i, n - i + 1);
}

static void copy_field(char *dst, size_t cap, const char *src, const char *key)
{
    if (strlen(src) >= cap) {
        fprintf(stderr, "dynamo-init: warning: value for %s truncated\n", key);
    }
    snprintf(dst, cap, "%s", src);
}

static void set_key(const char *key, const char *value)
{
    if (!strcmp(key, "name"))                        copy_field(opt_name, sizeof opt_name, value, key);
    else if (!strcmp(key, "version"))                copy_field(opt_version, sizeof opt_version, value, key);
    else if (!strcmp(key, "description"))            copy_field(opt_description, sizeof opt_description, value, key);
    else if (!strcmp(key, "ir.kind"))                copy_field(opt_kind, sizeof opt_kind, value, key);
    else if (!strcmp(key, "ir.profile"))             copy_field(v_profile, sizeof v_profile, value, key);
    else if (!strcmp(key, "abi.header"))             copy_field(v_header, sizeof v_header, value, key);
    else if (!strcmp(key, "abi.binding"))            copy_field(v_binding, sizeof v_binding, value, key);
    else if (!strcmp(key, "control_plane.entry"))    copy_field(v_entry, sizeof v_entry, value, key);
    else if (!strcmp(key, "control_plane.serialisation")) copy_field(v_serial, sizeof v_serial, value, key);
    else if (!strcmp(key, "data_plane.schemas"))     copy_field(v_schemas, sizeof v_schemas, value, key);
    else if (!strcmp(key, "data_plane.documents"))   copy_field(v_documents, sizeof v_documents, value, key);
    else if (!strcmp(key, "data_plane.homoiconic"))  copy_field(v_homo, sizeof v_homo, value, key);
    else if (!strcmp(key, "facets.analysis"))        copy_field(v_fa, sizeof v_fa, value, key);
    else if (!strcmp(key, "facets.rewrite"))         copy_field(v_fr, sizeof v_fr, value, key);
    else if (!strcmp(key, "facets.proof"))           copy_field(v_fp, sizeof v_fp, value, key);
    else if (!strcmp(key, "facets.synthesis"))       copy_field(v_fs, sizeof v_fs, value, key);
    else if (!strcmp(key, "benchmark.enabled"))      v_bench_enabled = (!strcmp(value, "true")) ? 1 : 0;
    else if (!strcmp(key, "benchmark.profile"))      copy_field(v_bench_profile, sizeof v_bench_profile, value, key);
    else fprintf(stderr, "dynamo-init: warning: scaffold script emitted unknown key '%s'\n", key);
}

/* Parse one "key = value" line. */
static void parse_line(char *line)
{
    char *eq = strchr(line, '=');
    if (!eq) {
        fprintf(stderr, "dynamo-init: warning: ignoring malformed scaffold line '%s'\n", line);
        return;
    }
    *eq = '\0';
    trim(line);
    trim(eq + 1);
    if (line[0] != '\0')
        set_key(line, eq + 1);
}

/* Render a comma-separated list as a TOML array of quoted strings. */
static void write_array(FILE *f, const char *list)
{
    const char *p = list;
    int first = 1;
    fputc('[', f);
    while (*p) {
        char item[256];
        const char *comma = strchr(p, ',');
        size_t len = comma ? (size_t)(comma - p) : strlen(p);
        if (len >= sizeof item)
            len = sizeof item - 1;
        memcpy(item, p, len);
        item[len] = '\0';
        trim(item);
        if (item[0] != '\0') {
            if (!first)
                fputs(", ", f);
            first = 0;
            fputc('"', f);
            for (const char *c = item; *c; c++) {
                if (*c == '"' || *c == '\\')
                    fputc('\\', f);
                fputc(*c, f);
            }
            fputc('"', f);
        }
        if (!comma)
            break;
        p = comma + 1;
    }
    fputc(']', f);
}

static void write_toml_string(FILE *f, const char *key, const char *value)
{
    fprintf(f, "%s = \"", key);
    for (const char *c = value; *c; c++) {
        if (*c == '"' || *c == '\\')
            fputc('\\', f);
        fputc(*c, f);
    }
    fputs("\"\n", f);
}

static int path_is_absolute(const char *p)
{
    return p[0] == '/';
}

static void run_scaffold_script(void)
{
    int fds[2];
    char absdir[4096];

    if (access(opt_script, X_OK) != 0)
        die("scaffold script is missing or not executable (it must carry a shebang)");

    if (!path_is_absolute(opt_dir) && !getcwd(absdir, sizeof absdir))
        die("cannot resolve the target directory");
    if (path_is_absolute(opt_dir))
        snprintf(absdir, sizeof absdir, "%s", opt_dir);
    else {
        char tmp[5200];
        snprintf(tmp, sizeof tmp, "%s/%s", absdir, opt_dir);
        if (strlen(tmp) >= sizeof absdir)
            die("target directory path is too long");
        memcpy(absdir, tmp, strlen(tmp) + 1);
    }

    /* Export the initialisation context to the scaffold script. */
    setenv("DYNAMO_PROJECT_DIR", absdir, 1);
    setenv("DYNAMO_SCHEMA_VERSION", SCHEMA_VERSION, 1);
    setenv("DYNAMO_IR_NAME", opt_name, 1);
    setenv("DYNAMO_IR_KIND", opt_kind, 1);
    setenv("DYNAMO_IR_VERSION", opt_version, 1);
    setenv("DYNAMO_IR_DESCRIPTION", opt_description, 1);

    if (pipe(fds) != 0)
        die("pipe failed");

    pid_t pid = fork();
    if (pid < 0)
        die("fork failed");
    if (pid == 0) {
        close(fds[0]);
        dup2(fds[1], STDOUT_FILENO);
        close(fds[1]);
        char *argv[] = { opt_script, NULL };
        execve(opt_script, argv, environ); /* shebang is honoured by the kernel */
        _exit(127);
    }
    close(fds[1]);

    FILE *r = fdopen(fds[0], "r");
    if (!r)
        die("fdopen failed");
    char line[1024];
    while (fgets(line, sizeof line, r))
        parse_line(line);
    fclose(r);

    int status = 0;
    if (waitpid(pid, &status, 0) < 0)
        die("waitpid failed");
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        die("scaffold script failed; no Dynamo.toml written");
}

static void write_project_file(void)
{
    char path[1200], tmp[1240];
    snprintf(path, sizeof path, "%s/%s", opt_dir, FILENAME);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);

    struct stat st;
    if (stat(path, &st) == 0)
        die("refusing to overwrite an existing Dynamo.toml");

    FILE *f = fopen(tmp, "w");
    if (!f)
        die("cannot create the project file");

    fputs("# Dynamo project file (dynamo.ir/v1).\n", f);
    fputs("# Generated by 'dynamo init' via dynamo-init. See docs/03-defining-an-ir.md.\n\n", f);
    write_toml_string(f, "schema", SCHEMA_VERSION);
    write_toml_string(f, "name", opt_name);
    write_toml_string(f, "version", opt_version);
    write_toml_string(f, "description", opt_description);

    fputs("\n[ir]\n", f);
    write_toml_string(f, "kind", opt_kind);
    write_toml_string(f, "profile", v_profile);

    fputs("\n[abi]\n", f);
    write_toml_string(f, "header", v_header);
    write_toml_string(f, "binding", v_binding);

    fputs("\n[control_plane]\n", f);
    write_toml_string(f, "entry", v_entry);
    fputs("serialisation = ", f);
    write_array(f, v_serial);
    fputc('\n', f);

    fputs("\n[data_plane]\n", f);
    write_toml_string(f, "schemas", v_schemas);
    write_toml_string(f, "documents", v_documents);
    if (v_homo[0] != '\0')
        write_toml_string(f, "homoiconic", v_homo);

    fputs("\n[facets]\n", f);
    fputs("analysis = ", f);   write_array(f, v_fa); fputc('\n', f);
    fputs("rewrite = ", f);    write_array(f, v_fr); fputc('\n', f);
    fputs("proof = ", f);      write_array(f, v_fp); fputc('\n', f);
    fputs("synthesis = ", f);  write_array(f, v_fs); fputc('\n', f);

    fputs("\n[benchmark]\n", f);
    fprintf(f, "enabled = %s\n", v_bench_enabled ? "true" : "false");
    write_toml_string(f, "profile", v_bench_profile);

    if (fclose(f) != 0)
        die("write failed");
    if (rename(tmp, path) != 0)
        die("cannot finalise the project file");
    printf("dynamo-init: wrote %s\n", path);
}

static void fill_defaults(void)
{
    snprintf(v_profile, sizeof v_profile, "facets/ir.%s.lua", opt_name);
    snprintf(v_header, sizeof v_header, "%s.h", opt_name);
    snprintf(v_entry, sizeof v_entry, "facets/ir.%s.lua", opt_name);
    snprintf(v_fa, sizeof v_fa, "facets/analysis.%s.lua", opt_name);
}

static void usage(FILE *f)
{
    fprintf(f,
        "usage: dynamo-init [--scaffold-script SCRIPT] [--name NAME]\n"
        "                   [--ir-kind KIND] [--version VERSION]\n"
        "                   [--description DESC] [TARGET_DIR]\n"
        "\n"
        "Writes TARGET_DIR/Dynamo.toml (default: current directory). The optional\n"
        "scaffold script is executed through its shebang and communicates with this\n"
        "wrapper via environment variables and key=value lines on stdout.\n");
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--scaffold-script")) {
            if (++i >= argc) die("--scaffold-script needs an argument");
            snprintf(opt_script, sizeof opt_script, "%s", argv[i]);
        } else if (!strcmp(argv[i], "--name")) {
            if (++i >= argc) die("--name needs an argument");
            snprintf(opt_name, sizeof opt_name, "%s", argv[i]);
        } else if (!strcmp(argv[i], "--ir-kind")) {
            if (++i >= argc) die("--ir-kind needs an argument");
            snprintf(opt_kind, sizeof opt_kind, "%s", argv[i]);
        } else if (!strcmp(argv[i], "--version")) {
            if (++i >= argc) die("--version needs an argument");
            snprintf(opt_version, sizeof opt_version, "%s", argv[i]);
        } else if (!strcmp(argv[i], "--description")) {
            if (++i >= argc) die("--description needs an argument");
            snprintf(opt_description, sizeof opt_description, "%s", argv[i]);
        } else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            usage(stdout);
            return 0;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "dynamo-init: unknown option '%s'\n", argv[i]);
            usage(stderr);
            return 2;
        } else {
            snprintf(opt_dir, sizeof opt_dir, "%s", argv[i]);
        }
    }

    if (mkdir(opt_dir, 0777) != 0 && errno != EEXIST)
        die("cannot create the target directory");

    fill_defaults();

    if (opt_script[0] != '\0')
        run_scaffold_script();

    if (opt_name[0] == '\0')
        die("project name must not be empty");
    if (opt_kind[0] == '\0')
        die("IR kind must not be empty");

    write_project_file();
    return 0;
}
