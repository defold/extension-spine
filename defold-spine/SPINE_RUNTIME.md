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

- `Animation` and `AnimationState` index timelines by property and expose
  per-channel blend sources. When an earlier track keys only part of a
  bone or color timeline, the remaining channels blend from setup each frame.
  Before the first key, replacement channels owned by an earlier entry on
  the same track fade toward setup while lower tracks keep their current
  values. Additive offsets leave the outgoing fade untouched until their
  first key, including when there is no lower track.
  Crossfades hold only the properties that the next animation replaces.
  A delayed key that leaves the lower track untouched holds nothing until
  playback reaches that key. Interrupted fades account for the weight each
  later key actually applies, including its alpha and any further interruption.
  The mixer samples each transition once per pose. Fully keyed transitions
  share their weight across channels. For gaps, delayed keys or additive
  offsets, the mixer links consecutive writers of each property on the
  same track when the animations change. Timelines in one entry that key
  the same property share its weight. If any timeline replaces the
  property, the transition consumes its share once, even when another
  timeline for that property has a delayed first key.
  Starting or cancelling a delay on a current track rebuilds property
  ownership and weights before the next pose, even without a time step.
  Replacing the animation on a current or outgoing entry also rebuilds
  the mix and clears the old timeline's rotation directions.
  Curves with different channel weights reuse Spine's own interpolation for
  each channel. Ordinary curves are still evaluated once. Instant timelines
  such as physics resets stay indexed but do not trigger per-channel mixing.
  Explicit setup and additive overrides still control the entire timeline so
  scripts can supply the base pose.
- `PathConstraintMixTimeline` and `SliderTimeline` advertise their additive
  support so the mixer fades the old value while adding the new offset.
  Before its first key an additive offset leaves that fade untouched.
- `PhysicsConstraintTimeline` keeps the global constraint index in the low
  32 bits of a property ID, so global wind and gravity have distinct weights.
- `AnimationState.cpp` dispatches reverse events in playback order on each
  side of a loop boundary and preserves the order of simultaneous events.
- `TrackEntry::markApplied()` restores both event cursors at the current
  playback time after a scene reload. Entries that have never been applied
  still deliver their first events normally.
- `SkeletonRenderer.cpp` skips clipping attachments on inactive bones while
  still honoring transparent masks on active bones. It skips empty commands
  before comparing vertex colors and caps batches at 65,536 vertices so
  rebased 16-bit indices cannot wrap.
- `Skin.cpp`, `Attachment`, `Slot.cpp` and `SlotPose` count pose references to
  runtime skin copies separately from skin ownership. The last skin or pose
  releases a copy. Imported attachments can be referenced by timelines and
  linked meshes, so the extension still retains displaced originals until
  their scene generation unloads.
- `Json.cpp` and `SkeletonJson.cpp` report malformed data and missing versions
  as load errors. Parent lookup visits only bones that have already loaded.
- `SkeletonBinary.cpp` keeps the original animation parsing error without reading
  another string from an invalid timeline.
