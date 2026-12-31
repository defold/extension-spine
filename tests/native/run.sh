#!/usr/bin/env bash
# Copyright 2026 The Defold Foundation
# Licensed under the Defold License version 1.0. See LICENSE.

set -euo pipefail

if [[ $# -gt 1 || ( $# -eq 1 && $1 != --with-defold ) ]]; then
    echo "Usage: $0 [--with-defold]" >&2
    exit 2
fi
cxx=${CXX:-c++}
flags=(-std=c++11 -UNDEBUG)
if [[ $# -eq 1 ]]; then
    sdk=$(cd -- "${DYNAMO_HOME:?Set DYNAMO_HOME to the unpacked defoldsdk directory}" && pwd)
    arch=$(uname -m)
    if [[ $arch == aarch64 ]]; then arch=arm64; fi
    case $(uname -s) in
        # Under Rosetta, clang can still default to arm64.
        Darwin) platform="$arch-macos"; flags+=(-arch "$arch" -DDM_PLATFORM_MACOS -DDM_PLATFORM_OSX) ;;
        Linux)  platform="$arch-linux"; flags+=(-DDM_PLATFORM_LINUX) ;;
        *) echo "The Defold integration test requires macOS or Linux." >&2; exit 2 ;;
    esac
fi

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.."
root=$PWD
build=$(mktemp -d "${TMPDIR:-/tmp}/spine-tests.XXXXXXXX")
trap 'rm -rf -- "$build"' EXIT

flags+=(-I"$root/defold-spine/include")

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

if [[ $# -eq 0 ]]; then
    exit 0
fi

src="$root/defold-spine"

echo "Running test_geometry for $platform with $sdk"
flags+=(-isystem "$sdk/sdk/include")
"$cxx" "${flags[@]}" -O2 -c "$src/commonsrc/geometry.cpp" -o "$build/geometry.o"
"$cxx" "${flags[@]}" tests/native/defold/test_geometry.cpp "$build"/*.o -o "$build/test_geometry"
"$build/test_geometry"

echo "Running test_vertices for $platform"
export PYTHONPATH="$sdk/ext/lib/python:$sdk/lib/python"
export PYTHONDONTWRITEBYTECODE=1
"$sdk/ext/bin/$platform/protoc" --plugin=protoc-gen-ddf="$sdk/bin/ddfc_cxx" --ddf_out="$build" \
    -I"$src/commonsrc" -I"$sdk/share/proto" -I"$sdk/ext/include" "$src/commonsrc/spine_ddf.proto"

# Share the production vertex writer between the layout and dispatch tests.
flags+=(-O1 -ffunction-sections -fdata-sections -fvisibility=hidden
    -DDM_DEBUG -DDDF_EXPOSE_DESCRIPTORS '-DDLIB_LOG_DOMAIN="SPINEEXT"'
    -I"$src/src" -I"$build" -isystem "$sdk/include" -isystem "$sdk/ext/include")
"$cxx" "${flags[@]}" -c "$src/commonsrc/vertices.cpp" -o "$build/vertices.o"
lib="$sdk/lib/$platform"
suffix=""
if [[ -f "$lib/libdlib_noasan.a" ]]; then suffix=_noasan; fi
libs=(-L"$lib" -ldlib$suffix -lprofile_null$suffix)
case $platform in
    *-macos) libs+=(-Wl,-dead_strip -framework Foundation) ;;
    *-linux) libs+=(-Wl,--gc-sections -ldmbedtls$suffix -lzip$suffix -ldl -lpthread -lz) ;;
esac
"$cxx" "${flags[@]}" tests/native/defold/test_vertices.cpp \
    "$build"/*.o "${libs[@]}" -o "$build/test_vertices"
"$build/test_vertices"

# test_render_cache includes comp_spine_model.cpp to reach the private dispatch.
# Use the SDK's null window and graphics adapters for real buffer uploads.
echo "Running test_render_cache for $platform"
libs=(-lgamesys -lrender -lgameobject -lresource -lscript -llua -lgraphics_null$suffix
    -lgraphics_proto$suffix -lplatform_null -lddf$suffix "${libs[@]}")
if [[ $platform == *-linux ]]; then
    # The Linux render and game object archives also reference these subsystems.
    libs=(-Wl,--start-group "${libs[@]}" -L"$sdk/ext/lib/$platform" -llz4 -limage_null$suffix
        -lgraphics_transcoder_null -lfont -lfont_render -lfont_richtext_null -linput -Wl,--end-group)
fi
"$cxx" "${flags[@]}" tests/native/defold/test_render_cache.cpp \
    "$src/src/res_spine_scene.cpp" "$src/src/spine_skin.cpp" "$src/commonsrc/spine_loader.cpp" \
    "$build/spine_ddf.cpp" "$build"/*.o "${libs[@]}" -o "$build/test_render_cache"
"$build/test_render_cache"
