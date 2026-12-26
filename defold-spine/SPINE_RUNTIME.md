# Spine Runtime Provenance

- Runtime: `spine-cpp`
- Upstream repository: <https://github.com/EsotericSoftware/spine-runtimes>
- Upstream branch: `4.3`
- Upstream commit: `a58210a5f2e4230ddf3a4286b3161d23ba773af0`
- Upstream source paths: `spine-cpp/include/spine` and `spine-cpp/src/spine`
- Imported destinations: `include/spine` and `commonsrc/spine`
- Runtime license: [`SPINE_RUNTIME_LICENSE`](SPINE_RUNTIME_LICENSE)
- Import date: `2026-12-26`

## Defold integration changes

Preserve these local changes when updating the runtime.

- `Animation.h`, `AnimationState.h` and `AnimationState.cpp` expose keyed properties
  and per-timeline blend sources. A track can override the source to support
  setup blending and additive tracks over script-controlled poses.
- `Json.cpp` and `SkeletonJson.cpp` report malformed data and missing versions
  as load errors. Parent lookup visits only bones that have already loaded.
- `SkeletonBinary.cpp` keeps the original animation parsing error without reading
  another string from an invalid timeline.
