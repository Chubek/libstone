#!/bin/bash
set -e

BUILD_TYPE="${1:-Release}"

echo "Building Moonpie (${BUILD_TYPE})..."

cmake -B build -DCMAKE_BUILD_TYPE="${BUILD_TYPE}"
cmake --build build -j$(nproc)

echo "Build complete!"
