#!/usr/bin/env bash
# Copyright 2026 The Defold Foundation
# Licensed under the Defold License version 1.0. See LICENSE.

set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.."
root=$PWD
build=$(mktemp -d "${TMPDIR:-/tmp}/spine-tests.XXXXXXXX")
trap 'rm -rf -- "$build"' EXIT

cxx=${CXX:-c++}
flags=(-std=c++11 -I"$root/defold-spine/include")

# Each suite defines its own main and Spine extension. Share the runtime objects.
(
    cd "$build"
    "$cxx" "${flags[@]}" -c "$root"/defold-spine/commonsrc/spine/*.cpp
)
for test_source in tests/native/test_*.cpp; do
    name=$(basename "$test_source" .cpp)
    echo "Running $name"
    "$cxx" "${flags[@]}" "$test_source" "$build"/*.o -o "$build/$name"
    "$build/$name"
done
