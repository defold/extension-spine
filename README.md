[![Actions Status Alpha](https://github.com/defold/extension-spine/actions/workflows/bob.yml/badge.svg)](https://github.com/defold/extension-spine/actions)

# Spine animations for Defold

> ### **Current Spine Runtime Version Supported: 4.3.xx**

Defold [native extension](https://www.defold.com/manuals/extensions/) for interacting with Spine animations.

Spine 4.3 requires Defold 1.14.4 or later for the public SIMD API.

[Manual, API and setup instructions](https://www.defold.com/extension-spine/) is available on the official Defold site.

## Pull requests
We happily accept [pull requests](https://github.com/defold/extension-spine/compare) that solve [reported issues](https://github.com/defold/extension-spine/issues).

## Running regression tests

Run the standalone checks from the repository root with Bash, a C++11
compiler and Python 3. These checks run without the Defold editor or the
Automation Bridge.

```sh
python3 -B -m unittest discover -s tests -p test_validate_spine_automation.py
./tests/native/run.sh
```

The native runner compiles the Spine runtime once in a temporary directory
and runs every `tests/native/test_*.cpp` suite. Set `CXX` to select the
compiler.

CI also tests the SIMD bounds calculation, Defold vertex writers and render dispatch. The cache tests
read back vertex and index buffers from Defold's null graphics adapter after
changing attachments, slot visibility and scenes between draws in one frame.
To include those tests locally on macOS or Linux, unpack
the [Defold 1.14.4 alpha SDK](https://d.defold.com/archive/alpha/be3e532cadd7f4a22083a5feaf99172c7d1e234c/engine/defoldsdk.zip)
and point `DYNAMO_HOME` at its `defoldsdk` directory.

```sh
DYNAMO_HOME=/path/to/defoldsdk ./tests/native/run.sh --with-defold
```

The [Bob suite](tests/bob/README.md) checks preview geometry through the
installed editor plugins. For game object and GUI tests, run the examples below.

## Validating the examples

The optional [Automation Bridge](https://github.com/defold/extension-automation-bridge/tree/2.7.0)
validator runs the examples in a desktop debug build. It needs both the
native extension and the matching Python wrapper.

1. Add the following line under `[project]` in the example project's
   `game.project` and run **Project → Fetch Libraries** in Defold.
   The example project already enables `[automation_bridge] application_api = 1`.

   ```ini
   dependencies#1 = https://github.com/defold/extension-automation-bridge/archive/refs/tags/2.7.0.zip
   ```

2. From the repository root, run the validator with the wrapper from the
   same release. For example, with a sibling checkout at tag `2.7.0`, run

   ```sh
   python3 scripts/validate_spine_automation.py --wrapper-root ../extension-automation-bridge/automation_bridge/automation-bridge-python
   ```

   You can omit `--wrapper-root` if you copied the wrapper to
   `automation-bridge-python/` in this project or installed it in your Python
   environment. The project copy takes precedence. Reports and screenshots
   go to `build/automation-results/`.

3. Remove the optional dependency and fetch libraries again when finished.

## Updating the Spine runtime version

Re-export JSON and binary skeletons with Spine 4.3. The 4.3 runtime rejects 4.2 exports.

The extension vendors the official Spine C++ runtime (`spine-cpp`) in two directories.

- `defold-spine/commonsrc/spine/` — runtime source files.
- `defold-spine/include/spine/` — runtime headers.

The runtime is compiled together with the native extension and editor plugins. The included runtime's major and minor version are recorded in `defold-spine/include/spine/Version.h`.

The game object allocator in [spine_loader.cpp](defold-spine/commonsrc/spine_loader.cpp) groups each skeleton's bones and slots into separate blocks. It relies on the allocation tags from `Skeleton.cpp` and the order in which the runtime creates these objects. When updating Spine, check those sites and run `tests/native/run.sh --with-defold` to verify ownership, fallback allocation and deferred destruction.

To update the runtime:

1. Review the upstream Spine runtime changelog for breaking changes.
2. Update the source files and headers from the desired `spine-cpp` revision. Review any Defold-specific changes and record the upstream branch and commit in [SPINE_RUNTIME.md](defold-spine/SPINE_RUNTIME.md).
3. Update the supported version in this README and `docs/index.md` if it changes.
4. Rebuild the editor plugins using the instructions below.
5. Verify editor previews and game builds on supported platforms, including both JSON and binary Spine assets. Update example assets if the required Spine export version changes.

## Updating the Spine extension plugin for the editor

Rebuild the plugin libraries and JAR after changing the native or Java plugin code, or shared runtime code.

The GUI plugin uses `IGuiCustomNode.migrateScene(GuiSceneMigrationContext)` and the `create`/`build` callbacks that receive `GuiBuildContext`, task, node and layout arguments. Bob shares one context across all custom nodes in each GUI task. Use the matching Defold SDK when rebuilding it, and update Bob and the Spine plugin together when building legacy GUI files.

### Bob validation

Bob rejects missing or incorrectly typed Spine scene selections and unknown animation or skin names in both GUI nodes and Spine models. Empty animation and skin names are allowed; an empty skin selects the default skin. The literal skin name `default` is rejected, matching the editor. Scene data must be `.spinejson` or `.skel`, scene atlases must be `.atlas`, and models require a `.material` resource.

GUI validation runs after template and layout overrides are resolved. GUI errors identify the node and layout. Skeleton data is a direct build dependency, so removing an animation or skin also revalidates its consumers during incremental builds.

Compiled Spine GUI nodes use automatic size mode in every layout, matching the editor, including when source files omit the size mode or contain the old manual value.

The Spine plugin also migrates legacy `TYPE_SPINE` nodes, old Spine fields on custom nodes, and `spine_scenes` resource lists before Bob resolves dependencies or inheritance. Sparse template and layout overrides preserve inherited values, including explicit resets to an empty string or `false`. Existing custom properties take precedence over legacy fields. These conversions happen in memory; Bob does not rewrite source GUI files.

Run the integration checks against a Bob JAR with the callbacks and the rebuilt plugin. The runner uses `BOB`, falling back to `$DYNAMO_HOME/share/java/bob.jar`, like the plugin build script:

```sh
BOB=/path/to/bob.jar ./tests/bob/run.sh
```

The [Bob test suite](tests/bob/README.md) lives outside the `defold-spine` extension directory. It creates temporary projects and checks compiled output using the actual Java and native plugins. It includes the Spine migration regressions moved from Bob, Java ports of editor build regressions, resource and metadata validation, parallel GUI tasks, and incremental and cached builds.

### Building locally

Run the following from the repository root, using Bash and a Java installation compatible with your chosen Bob version. The current CI workflow uses Java 25.

Download `bob.jar` for the desired Defold version and place it in the repository root, then run:

```sh
java -jar bob.jar resolve
./build.sh
```

The build script builds plugins for:

- macOS: x86_64 and arm64
- Linux: x86_64 and arm64
- Windows: x86_64

Generated libraries are copied to `defold-spine/plugins/lib/`, and the JAR is copied to `defold-spine/plugins/share/`. Include updated artifacts with the corresponding source changes.

To build only selected platforms, invoke the underlying script directly:

```sh
BOB=bob.jar ./utils/build_plugins.sh arm64-macos x86_64-linux
```

The script uses the remote build server at `https://build-stage.defold.com` by default. Set `SERVER` to use another server. The Defold SDK version is derived from Bob unless `DEFOLDSDK` is set explicitly.

See the [build workflow](.github/workflows/build-and-commit.yml) for the current CI setup, including Linux shared library dependencies.

### Building with GitHub Actions

Run the **Build and commit artifacts** workflow on the branch containing your changes. Select a Defold release tag, or use `latest` for the latest stable release.

The workflow resolves dependencies, builds all editor plugins, and commits and pushes any generated artifact changes to the selected branch.
