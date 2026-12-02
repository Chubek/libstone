#!/bin/sh
# Example scaffold script for the dynamo-init IPC contract. Executed through
# its shebang by dynamo-init; receives the initialisation context as
# environment variables and prints "key = value" lines on stdout.
set -eu

mkdir -p "$DYNAMO_PROJECT_DIR/facets" "$DYNAMO_PROJECT_DIR/contracts"

# The scaffold may create files relative to DYNAMO_PROJECT_DIR.
printf '/* Illustrative ABI declaration scaffolded by dynamo init. */\n' \
    > "$DYNAMO_PROJECT_DIR/$DYNAMO_IR_NAME.h"
printf -- '-- Illustrative control-plane scaffold for %s (%s).\n' \
    "$DYNAMO_IR_NAME" "$DYNAMO_IR_KIND" \
    > "$DYNAMO_PROJECT_DIR/facets/ir.$DYNAMO_IR_NAME.lua"
printf -- '-- Illustrative analysis facet scaffold.\n' \
    > "$DYNAMO_PROJECT_DIR/facets/analysis.$DYNAMO_IR_NAME.lua"
printf '{}\n' > "$DYNAMO_PROJECT_DIR/contracts/placeholder.schema.json"
printf '{"kind": "placeholder"}\n' \
    > "$DYNAMO_PROJECT_DIR/contracts/placeholder.json"
printf ';; Illustrative homoiconic contract scaffold.\n' \
    > "$DYNAMO_PROJECT_DIR/contracts/homoiconic.scm"

# Overrides and additions for the Dynamo.toml template.
echo "name = $DYNAMO_IR_NAME"
echo "description = A stack VM scaffolded by the example scaffold script"
echo "abi.header = $DYNAMO_IR_NAME.h"
echo "data_plane.homoiconic = contracts/homoiconic.scm"
echo "facets.analysis = facets/analysis.$DYNAMO_IR_NAME.lua"
