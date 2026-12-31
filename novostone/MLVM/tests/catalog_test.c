#include "MLVM/backend/native_modules.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static size_t test_bekern_catalog(void) {
    const struct {
        const char *prefix;
        const char *name;
        const mlvm_catalog_entry *entry;
        const char *operation;
        size_t kernel_count, operation_count;
    } families[] = {
        {"bekern.arch.", "bekern.arch.amd64_abi",
         mlvm_bekern_arch_amd64_abi_entry(), "classify_arg", 97, 367},
        {"bekern.codegen.", "bekern.codegen.frame_lowering",
         mlvm_bekern_codegen_frame_lowering_entry(), "lower_frame", 8, 25},
        {"bekern.isel.", "bekern.isel.instruction_selection",
         mlvm_bekern_isel_instruction_selection_entry(), "select_instructions", 9, 27},
        {"bekern.layout.", "bekern.layout.block_placement",
         mlvm_bekern_layout_block_placement_entry(), "chain_blocks", 4, 12},
        {"bekern.peephole.", "bekern.peephole.branch_folding",
         mlvm_bekern_peephole_branch_folding_entry(), "fold_branch", 6, 18},
        {"bekern.regalloc.", "bekern.regalloc.linear_scan",
         mlvm_bekern_regalloc_linear_scan_entry(), "scan_allocate", 10, 30},
        {"bekern.schedule.", "bekern.schedule.list_scheduling",
         mlvm_bekern_schedule_list_scheduling_entry(), "schedule_dag", 8, 24}
    };
    const mlvm_catalog_entry *machine_copy = mlvm_catalog_find("bekern.peephole.copy_propagation");
    const mlvm_catalog_entry *ir_copy = mlvm_catalog_find("langsys.optimization.copy_propagation");
    const mlvm_catalog_entry *object_writer = mlvm_bekern_codegen_object_writer_entry();
    size_t i, j, total = 0;
    for (i = 0; i < sizeof(families) / sizeof(families[0]); ++i) {
        size_t kernels = 0, operations = 0;
        assert(families[i].entry == mlvm_catalog_find(families[i].name));
        assert(mlvm_catalog_advertises(families[i].entry, families[i].operation));
        for (j = 0; j < MLVM_CATALOG_COUNT; ++j) {
            const mlvm_catalog_entry *entry = &mlvm_catalog[j];
            if (strncmp(entry->name, families[i].prefix, strlen(families[i].prefix)))
                continue;
            assert(!strcmp(entry->executor_source, "native"));
            ++kernels;
            operations += entry->operation_count;
        }
        assert(kernels == families[i].kernel_count);
        assert(operations == families[i].operation_count);
        total += kernels;
    }
    assert(total == 142);
    assert(mlvm_catalog_advertises(machine_copy, "propagate_copies"));
    assert(mlvm_catalog_advertises(ir_copy, "propagate_copies"));
    assert(!strcmp(machine_copy->input_types[0], "machine_ir"));
    assert(!strcmp(ir_copy->input_types[0], "ir"));
    assert(!strcmp(object_writer->stage, "analysis"));
    assert(mlvm_catalog_advertises(object_writer, "normalize"));
    assert(!strcmp(object_writer->input_types[1], "instructions"));
    assert(!strcmp(object_writer->output_types[0], "machine_ir"));
    return total;
}

int main(void) {
    const mlvm_catalog_entry *fold = mlvm_catalog_find("langsys.optimization.constant_folding");
    const mlvm_catalog_entry *schedule = mlvm_catalog_find("langsys.polyhedral.schedule");
    const mlvm_catalog_entry *extra = mlvm_catalog_find("langsys.validator.type_soundness");
    const char *ops[] = {"emit_x", "parse_x", "build_cfg"};
    char name[8];
    size_t i, j, langsys_count = 0, ilkern_count = 0;
    size_t bekern_count = test_bekern_catalog();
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
    assert(ilkern_count == 97);
    assert(mlvm_catalog_advertises(mlvm_catalog_find("ilkern.metaprog.script_bridge"), "eval_block"));
    assert(MLVM_CATALOG_COUNT == langsys_count + ilkern_count + bekern_count);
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
