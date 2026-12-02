#!/bin/sh
# Illustrative scaffold script for `dynamo init --scaffold-script`.
# The planned driver executes a scaffold through its shebang; any language is
# allowed. This one only prints the intended project shape and never runs as
# part of a build.
set -eu
cat <<'EOF'
threeaddr/
  Dynamo.toml
  threeaddr.h
  facets/ir.threeaddr.lua
  facets/analysis.threeaddr.lua
  facets/rewrite.threeaddr.lua
  contracts/*.schema.json
EOF
