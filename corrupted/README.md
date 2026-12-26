# SkeletonBinary corruption fixtures

Open only the numbered `.go` files in `/corrupted`. Everything they reference is
under `/corrupted`; `_assets` is implementation detail, not an editor entry point.

The atlas-specific cases intentionally load successfully when their raw `.skel`
resource is inspected without an atlas. Opening the root `.go` supplies the local
atlas and exercises the intended attachment-loader failure.

| Open this root file | Corruption | Branch exercised | Expected editor result |
| --- | --- | --- | --- |
| `00_valid_control.go` | Valid binary control with a region and empty idle animation. | Control (not corrupt) | Opens, renders a tiny region, and updates without an error. |
| `01_truncated_header.go` | Eight-byte file rejected by ReadSkeletonData before parsing. | spine_loader.cpp: size < 9 | Fatal resource error; editor remains responsive. |
| `02_missing_version.go` | Header contains a null version string. | SkeletonBinary.cpp: missing version | Fatal version mismatch resource error. |
| `03_version_mismatch.go` | Header declares Spine 3.8 for a 4.3 runtime. | SkeletonBinary.cpp: version prefix mismatch | Fatal version mismatch resource error. |
| `04_missing_region.go` | Region attachment names a region absent from the local atlas. | spine_loader.cpp: missing region | Fatal atlas/region error when the root GO is opened. |
| `05_missing_mesh_region.go` | Mesh attachment names a region absent from the local atlas. | spine_loader.cpp: missing mesh region | Fatal atlas/region error; allocated mesh arrays are cleaned up. |
| `06_missing_region_sequence.go` | Region sequence resolves to atlas regions that do not exist. | spine_loader.cpp: missing region sequence frame | Fatal sequence-loading error when the root GO is opened. |
| `07_missing_mesh_sequence.go` | Mesh sequence resolves to atlas regions that do not exist. | spine_loader.cpp: missing mesh sequence frame | Fatal sequence-loading error; mesh arrays and sequence are cleaned up. |
| `08_missing_linked_mesh_region.go` | Linked mesh uses an atlas path that does not exist. | spine_loader.cpp: missing linked mesh region | Fatal atlas/region error while creating the linked mesh. |
| `09_missing_linked_mesh_parent.go` | Linked mesh names a parent attachment that is absent. | SkeletonBinary.cpp: linked-mesh source lookup | Fatal 'Source mesh not found' resource error. |
| `10_invalid_slot_timeline.go` | Animation contains an unknown slot timeline type. | SkeletonBinary.cpp: slot timeline default branch | Fatal 'Invalid slot timeline type' resource error. |
| `11_invalid_bone_timeline.go` | Animation contains an unknown bone timeline type. | SkeletonBinary.cpp: bone timeline default branch | Fatal 'Invalid bone timeline type' resource error. |
| `12_missing_deform_attachment.go` | Animation deform timeline references an absent attachment. | SkeletonBinary.cpp: attachment timeline lookup | Fatal 'Timeline attachment not found' resource error. |
| `13_unknown_attachment_type.go` | Skin attachment has the unused type value 7. | SkeletonBinary.cpp: attachment switch default / readSkin NULL | Fatal 'Error reading attachment' resource error. |
| `14_non_finite_transform.go` | Valid structure contains NaN as the root bone X position. | Operation path after a successful binary load | Must not crash while creating, updating, or previewing the skeleton. |
| `15_no_attachments.go` | Valid binary with a slot but no attachments. | Editor render path with empty vertex and index buffers | Opens with an empty preview and updates without an error. |

## Known limits

- `SkeletonBinary::readSkeletonDataFile` is not used by the editor buffer path,
  so its missing-file branch cannot be reached by a linked editor asset.
- Linked meshes require an in-range skin index. Out-of-range indices would
  cause undefined behavior in the runtime and are omitted.
- Allocation-failure branches require fault-injected allocation, not file data.
- The eight-byte truncation case covers the loader's safe length guard. Deeper
  truncations are omitted until `SkeletonBinary.cpp` checks `input.end` on reads.

Regenerate or verify the deterministic assets with:

```sh
python3 corrupted/_assets/tools/generate.py
python3 corrupted/_assets/tools/generate.py --check
```
