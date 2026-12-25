## Cool features:
- Perfect Startpos Switcher compatibility (doesnt break frame alignments)
- Death recorder mode (include deaths in your macros)
- 3 accuracy modes:
    - vanilla (100% accurate and the default mode)
    - input fixes
    - frame fixes
- Continue button (to continue recording your macros faster)
- Renderer
- Improved Show Trajectory


Vibecoded 😿🪦

## Building

l1upBot supports **GD 2.2081** (Geode 5) and **GD 2.2091** (Geode 6). The two use different Geode SDKs, so the same source is built twice. Each GD version has its own folder in `targets/` with its own `mod.json`:

```
src/                 shared code (Compat.hpp handles the Geode 5 / Geode 6 differences)
targets/2.2081/      mod.json + CMakeLists.txt for Geode 5 / GD 2.2081
targets/2.2091/      mod.json + CMakeLists.txt for Geode 6 / GD 2.2091
cmake/               build setup shared by both targets
scripts/             check_targets.py (keeps the two mod.json files in sync)
```

**GitHub Actions:** push to `main`. `build-2.2081.yml` and `build-2.2091.yml` each build every platform and upload one combined `.geode` as a run artifact.

**Locally:** point `GEODE_SDK` at the matching SDK, then build the target folder:

```sh
geode build -p targets/2.2091      # or: cmake -B build -S targets/2.2091 && cmake --build build
```

For 2.2081 the workflow pins `geode-sdk/bindings` to the last commit before Geode 5.11.2 (see `build-2.2081.yml`). To do the same locally, check out that commit, set `GEODE_BINDINGS_REPO_PATH` to the checkout and add `-DSKIP_BUILDING_CODEGEN=OFF` to the cmake configure command.

Settings, version and dependencies are the same in both `mod.json` files, only `geode` and `gd` differ. When you change one, change the other and run `python3 scripts/check_targets.py`. Anything that differs between the two games or SDKs goes in `src/Compat.hpp`, not in `#if` blocks around the code.
