#include <dynamo/embed.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failed line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void) {
    const char *source = "return { name = 'gssa', kind = 'graphical',"
                         " kinds = {'value', 'return'} }";
    const char *json = "{\"protocol\":\"dynamo.ssa-program.v1\",\"ir\":\"gssa\","
                       "\"entry\":\"entry\",\"parameters\":[],"
                       "\"blocks\":[{\"id\":\"entry\",\"instructions\":[{\"op\":\"ret\"}]}]}";
    dynamo_model_v1 *model = NULL;
    const char *name = NULL;
    char error[128];
    size_t count = 9;
    CHECK(dynamo_embed_abi_version_v1() == 1);
    CHECK(dynamo_model_build_v1("gssa", "graphical", "control.lua", source,
                                NULL, 0, &model, error, sizeof error) == DYNAMO_OK_V1);
    CHECK(model != NULL);
    CHECK(dynamo_model_name_v1(model, &name) == DYNAMO_OK_V1 && strcmp(name, "gssa") == 0);
    CHECK(dynamo_model_operation_count_v1(model, &count) == DYNAMO_OK_V1);
    CHECK(dynamo_model_operation_name_v1(model, count, &name) == DYNAMO_OUT_OF_RANGE_V1 && !name);
    CHECK(dynamo_model_verify_ssa_v1(model, json, strlen(json), &count, error, sizeof error) == DYNAMO_OK_V1);
    CHECK(count == 0);
    CHECK(dynamo_model_verify_ssa_v1(model, "{", 1, &count, error, sizeof error) == DYNAMO_INVALID_PROGRAM_V1);
    CHECK(error[0] != 0);
    {
        const char *invalid = "{\"protocol\":\"dynamo.ssa-program.v1\",\"ir\":\"gssa\","
            "\"entry\":\"entry\",\"parameters\":[],"
            "\"blocks\":[{\"id\":\"entry\",\"instructions\":[]}]}";
        char small[2] = {'x', 'x'};
        CHECK(dynamo_model_verify_ssa_v1(model, invalid, strlen(invalid), &count,
                                         small, sizeof small) == DYNAMO_INVALID_PROGRAM_V1);
        CHECK(count > 0 && small[1] == '\0');
    }
    CHECK(dynamo_model_verify_ssa_v1(model, NULL, 0, &count, error, sizeof error) == DYNAMO_INVALID_ARGUMENT_V1);
    CHECK(dynamo_model_verify_ssa_v1(model, json, strlen(json), &count, NULL, 1) == DYNAMO_INVALID_ARGUMENT_V1);
    dynamo_model_destroy_v1(model);
    model = NULL;
    CHECK(dynamo_model_build_v1("gssa", "graphical", "bad", "return {", NULL, 0,
                                &model, error, sizeof error) == DYNAMO_INVALID_SOURCE_V1);
    CHECK(model == NULL && error[0] != 0);
    CHECK(dynamo_model_build_v1("gssa", "graphical", "x", source, NULL, 1,
                                &model, error, sizeof error) == DYNAMO_INVALID_ARGUMENT_V1);
    CHECK(dynamo_model_build_v1("test", "linear", "x",
        "return { name='test', kind='linear', operations={ {name='foo', operands={}} } }",
        NULL, 0, &model, error, sizeof error) == DYNAMO_OK_V1);
    CHECK(dynamo_model_operation_count_v1(model, &count) == DYNAMO_OK_V1 && count == 1);
    CHECK(dynamo_model_operation_name_v1(model, 0, &name) == DYNAMO_OK_V1 && strcmp(name, "foo") == 0);
    dynamo_model_destroy_v1(model);
    dynamo_model_destroy_v1(NULL);
    {
        const char *canonical = "{\"protocol\":\"dynamo.semantic-model/v1\","
            "\"version\":\"1.0.0\",\"name\":\"constant\",\"operations\":["
            "{\"name\":\"value\",\"introduced\":\"1.0.0\",\"representation\":\"linear\","
            "\"operands\":[],\"results\":[{\"name\":\"r\",\"type\":\"int:8\"}],"
            "\"traits\":[\"Pure\"],\"effects\":[\"Pure\"],\"constraints\":[],"
            "\"semantics\":\"(Const 8 42)\"}]}";
        dynamo_model_v2 *loaded = NULL;
        dynamo_artifact_v2 *artifact = NULL;
        uint64_t value = 0;
        const char *data = NULL;
        size_t bytes = 0;
        CHECK(dynamo_embed_abi_version_v2() == 2);
        CHECK(dynamo_model_load_v2(canonical, strlen(canonical), &loaded, NULL, 0) == DYNAMO_OK_V2);
        CHECK(dynamo_model_execute_v2(loaded, "value", NULL, 0, 1, &value, NULL, 0) == DYNAMO_OK_V2);
        CHECK(value == 42);
        CHECK(dynamo_model_artifact_v2(loaded, 0, &artifact, error, sizeof error) ==
              DYNAMO_UNSUPPORTED_V2 && !artifact && error[0]);
        CHECK(dynamo_model_artifact_v2(loaded, DYNAMO_ARTIFACT_C11_V2, &artifact, NULL, 0) ==
              DYNAMO_OK_V2);
        dynamo_model_destroy_v2(loaded);
        CHECK(dynamo_artifact_data_v2(artifact, &data, &bytes) == DYNAMO_OK_V2);
        CHECK(bytes == strlen(data) && strstr(data, "UINT64_C(42)"));
        dynamo_artifact_destroy_v2(artifact);
    }
    return 0;
}
