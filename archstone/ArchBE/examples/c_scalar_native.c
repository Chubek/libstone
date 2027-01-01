/* An embeddable C-facing Typed TAC client. Link against generated TypedTACIR,
 * TypedTACBackend and Backend for the selected ArchDB. Emits real native GAS. */
#include "TypedTACBackend.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#define TY(k,w) ir_type((k), (w), 0)
#define I32 TY(IR_TYPE_SINT,32)
#define WORD TY(IR_TYPE_UINT,64)
#define PTR TY(IR_TYPE_ADDRESS,64)
#define NONE IR_TEMP_NONE

int main(void)
{
    IR_Program p;
    IR_Block entry;
    IR_Temp x, addr, value, result, token, next;
    IR_Type args[] = { I32 };
    ArchMLTACImport callee = { "increment", I32, args, 1 };
    ArchMLTACEnvironment env = { .imports = &callee, .import_count = 1 };
    ArchMLBackendArtifact artifact = {0};
    ArchMLBackendDiagnostic diagnostic;
    ir_program_init(&p);
    entry = ir_add_block(&p, "entry");
    x = ir_add_parameter(&p, I32, "x");
    addr = ir_add_parameter(&p, PTR, "destination");
    token = ir_build_effect_start(&p, entry, 0);
    result = ir_build_call(&p, entry, "increment", I32, &x, 1, token, 0, &next);
    token = next;
    value = ir_build_unary(&p, entry, IR_OP_CONVERT, WORD, result);
    { IR_Temp store_args[] = { addr, value };
      (void)ir_build_effect_op(&p, entry, IR_OP_STORE, TY(IR_TYPE_VOID, 0), store_args, 2,
                              token, 0, &next); }
    assert(ir_build_return(&p, entry, result, next));
    if (archml_typed_tac_backend_compile_c_scalar(&p, "compile_store_call", &env, NULL, 0,
                                                &artifact, &diagnostic) != ARCHML_BACKEND_OK) {
        fprintf(stderr, "%s\n", diagnostic.message);
        ir_program_destroy(&p);
        return EXIT_FAILURE;
    }
    assert(fwrite(artifact.data, 1, artifact.size, stdout) == artifact.size);
    archml_backend_artifact_destroy(&artifact);
    ir_program_destroy(&p);
    return EXIT_SUCCESS;
}
