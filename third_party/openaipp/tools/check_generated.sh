#!/bin/sh
# Fail if the checked-in generated endpoint header differs from the spec.
set -eu
cd "$(dirname "$0")/.."
python3 tools/generate_endpoints.py --check
