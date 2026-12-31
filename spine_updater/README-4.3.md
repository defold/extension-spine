# Spine 4.3 sample-data provenance

`upgrade_samples_43.py` reproduces the project sample-data upgrade without
disabling or weakening the Spine runtime's version compatibility check.

The official JSON and binary exports come from
the Esoteric Software `spine-runtimes` repository, branch `4.3`, commit
[`a58210a5`](https://github.com/EsotericSoftware/spine-runtimes/commit/a58210a5f2e4230ddf3a4286b3161d23ba773af0) (2026-12-24).

- `examples/coin/export/coin-pro.json`
- `examples/owl/export/owl-pro.json`
- `examples/spineboy/export/spineboy-pro.json`
- `examples/spineboy/export/spineboy-pro.skel`
- `examples/tank/export/tank-pro.json`
- `examples/celestial-circus/export/celestial-circus-pro.json`

The two files under `assets/mix_skins/spineboy` use that official 4.3 spineboy
export as their skeleton and animation base. Their project-owned `skins` arrays
are retained, with the required `parent` to `source` key rename for linked meshes
in the 4.3 schema. No attachment value changes. The updater adds the three
skin-required transform constraints used by `blue_body`, translated to the Spine
4.3 `constraints` and `properties` schema and inserted at their original
update-order positions.

The official hoverboard animation deforms three meshes that the custom files
store in `original_body` instead of `default`. The updater moves only those
three timeline lookup keys (`front-foot`, `front-shin`, and `rear-foot`) to
`original_body`; their 4.3 timeline values are unchanged, and the preserved
mesh vertex data is identical to the official 4.3 source meshes.

The sequence, squirrel, custom-resource squirrel, and two instance samples have
no constraints and use only JSON fields accepted unchanged by the 4.3 parser.
For these five files, the updater changes only `skeleton.spine` to `4.3` and
asserts that no other parsed JSON value changes.

In the additive drift regression sample, the updater moves the setup IK
constraint into the 4.3 `constraints` array and preserves the animation timelines.

Run the updater from the project root using the recorded upstream revision.

```sh
git clone --branch 4.3 https://github.com/EsotericSoftware/spine-runtimes.git
git -C spine-runtimes checkout a58210a5f2e4230ddf3a4286b3161d23ba773af0
python3 spine_updater/upgrade_samples_43.py spine-runtimes/examples
```

The updater validates the complete project `.spinejson` manifest, JSON syntax,
4.3 version prefixes, required bones/skins/animations, custom skin and
constraint references, constraint ordering, and unchanged atlas attachment
path sets for the five official JSON samples.
