#include "typus_embed.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(int ok, const char *why, typus_result *r) {
    if (!ok) {
        fprintf(stderr, "%s: %s\n", why, r->error ? r->error : "no diagnostic");
        exit(1);
    }
    typus_result_dispose(r);
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    typus_session *s = NULL, *other = NULL;
    typus_result r = {0};
    check(typus_embed_version() == 1, "ABI version", &r);
    check(typus_session_create(argv[1], 0, &s, &r) == TYPUS_OK, "create", &r);
    check(typus_load_source(s, "module Inline\ndef answer : Int = 42", "inline.typ", NULL, &r)
          == TYPUS_OK, "inline", &r);
    typus_status status = typus_request(s,
        "{\"version\":1,\"op\":\"normalize\",\"args\":{\"expression\":\"answer\"}}", &r);
    check(status == TYPUS_OK && r.json && strcmp(r.json, "\"42\"") == 0, "normalize", &r);
    check(typus_load_source(s, "primitive Bad : Type\ndef invalid : Bool = 1", NULL, NULL, &r)
          == TYPUS_ERROR, "invalid load", &r);
    status = typus_request(s, "{\"version\":1,\"op\":\"infer\",\"args\":{\"expression\":\"Bad\"}}", &r);
    check(status == TYPUS_ERROR && r.error, "rollback", &r);
    check(typus_session_create(argv[1], 0, &other, &r) == TYPUS_OK, "second session", &r);
    status = typus_request(other, "{\"version\":1,\"op\":\"infer\",\"args\":{\"expression\":\"answer\"}}", &r);
    check(status == TYPUS_ERROR, "isolated sessions", &r);
    char path[4096];
    snprintf(path, sizeof(path), "%s/examples/STLC.typ", argv[1]);
    check(typus_load_file(other, path, &r) == TYPUS_OK, "file", &r);
    status = typus_request(other,
        "{\"version\":1,\"op\":\"infer_object\",\"args\":{\"expression\":\"Plus(Integer(1),Integer(2))\"}}", &r);
    check(status == TYPUS_OK && r.json && strstr(r.json, "TInt") && strstr(r.json, "T_Plus"), "object judgment", &r);
    status = typus_infer_object(other, "Var(\"x\")", "extend(Empty,\"x\",TInt)", &r);
    check(status == TYPUS_OK && r.json && strstr(r.json, "TInt"), "direct object inference", &r);
    status = typus_verify_object(other, "Integer(1)", "TBool", NULL, &r);
    check(status == TYPUS_ERROR, "direct object rejection", &r);
    status = typus_infer_core(s, "\"a\\n\" ", &r);
    check(status == TYPUS_OK && strcmp(r.json, "\"String\"") == 0, "direct literal inference", &r);
    typus_session_destroy(other);
    typus_session_destroy(s);
    return 0;
}
