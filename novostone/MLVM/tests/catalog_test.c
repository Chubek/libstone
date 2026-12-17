#include "MLVM/catalog.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    const mlvm_catalog_entry *fold = mlvm_catalog_find("langsys.optimization.constant_folding");
    const mlvm_catalog_entry *schedule = mlvm_catalog_find("langsys.polyhedral.schedule");
    const mlvm_catalog_entry *extra = mlvm_catalog_find("langsys.validator.type_soundness");
    const char *ops[] = {"emit_x", "parse_x", "build_cfg"};
    char name[8];
    size_t i, j, langsys_count = 0, ilkern_count = 0;
    for (i = 0; i < MLVM_CATALOG_COUNT; ++i) {
        assert(mlvm_catalog[i].operation_count);
        if (!strncmp(mlvm_catalog[i].name, "langsys.", 8))
            ++langsys_count;
        if (!strncmp(mlvm_catalog[i].name, "ilkern.", 7))
            ++ilkern_count;
        for (j = i + 1; j < MLVM_CATALOG_COUNT; ++j)
            assert(strcmp(mlvm_catalog[i].name, mlvm_catalog[j].name));
    }
    assert(langsys_count == 149);
    assert(ilkern_count == 96);
    assert(MLVM_CATALOG_COUNT == langsys_count + ilkern_count);
    assert(fold && fold->operation_count == 2);
    assert(mlvm_catalog_advertises(fold, "propagate_literals"));
    assert(!mlvm_catalog_advertises(fold, "parse"));
    assert(!mlvm_catalog_find(NULL));
    assert(!mlvm_catalog_advertises(NULL, "x"));
    assert(!strcmp(mlvm_catalog_complexity(fold), "O(n)"));
    assert(!strcmp(mlvm_contract_complexity("x.abc", ops, 3), "O(n)"));
    assert(!strcmp(mlvm_contract_complexity("x.loop", ops + 2, 1), "O(V+E)"));
    assert(mlvm_contract_algorithm(fold->name, name, sizeof(name)) == 17);
    assert(!strcmp(name, "constan"));
    assert(schedule && !strcmp(mlvm_catalog_complexity(schedule), "ISL-dependent"));
    assert(!strcmp(schedule->contract_backend, "islpy"));
    assert(strstr(schedule->metadata_json, "\"operations\""));
    assert(extra && extra->operation_count == 3);
    assert(!strcmp(extra->operations[0], "validate_input"));
    puts("catalog tests passed");
    return 0;
}
