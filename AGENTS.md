# AGENTS.md

Orientation for coding agents working on this repository. User-facing docs are in `README.md`; build details, the
preset format and the full action API are in `DEVELOPERS.md` (read the relevant section before changing those areas).

## What this is

SOURCE is a sampler that loads sounds from Freesound. The active part of the repo is the **sampler engine and native
UI** in `SourceSampler/`: a JUCE 9 audio plugin (CMake) built as macOS AU/VST3/Standalone, Linux Standalone/VST3/LV2,
Windows Standalone/VST3, and an iPad Standalone + AUv3. Releases are on GitHub (`v1.x`, version in
`SourceSampler/CMakeLists.txt`).

Other top-level folders are older parts of the project (hardware unit on the Elk/Raspberry Pi platform, Push 2
controller, Python bindings): `elk_platform/`, `SourceShepherdPush2Controller/`, `pysource/`, `fabfile.py`,
`installer/`. They talk to the engine through the same action messages; don't break those (see "Actions" below).

## Layout (SourceSampler/)

- `Source/SourceSampler.{h,cpp}`: the sampler: state (`juce::ValueTree state`), presets, global settings, action
  handling (`actionListenerCallback`), Freesound queries, tempo.
- `Source/SourceSamplerSound.{h,cpp}`: `SourceSound` (a sound of the preset: parameters, MIDI CC mappings,
  modulators, loading/downloading) and `SourceSamplerSound` (one loaded sample in the synth).
- `Source/SourceSamplerVoice.{h,cpp}`: rendering, per-voice MPE overrides and modulators (LFO/ADSR/steps), state
  published for the UI (play position, modulator history).
- `Source/SourceSamplerSynthesiser.{h,cpp}`: the `juce::Synthesiser` (voices, MPE routing, current BPM).
- `Source/PluginProcessor.{h,cpp}`: plugin wrapper; picks the tempo source each block (Link > host > global BPM).
- `Source/SourceLink.{h,cpp}`: Ableton Link / Link Audio (iPad standalone only, `SOURCE_LINK`).
- `Source/SourceFxChain.*`, `FreesoundSearch.*`, `FreesoundAPI.*`, `DownloadPool.h`, `Tsne.h`: effects, search,
  Freesound API, background downloads, t-SNE for the search map.
- `Source/defines_source.h`: action names, IDs (`SourceIDs::`), defaults (`SourceDefaults::`).
- `Source/helpers_source.h`: state builders and pure helpers (note layouts, MPE curves, modulator math, sync divisions).
- `Source/SourceParameters.h` + `data_for_code_gen.csv` + `generate_code.py`: per-sound parameters are code-generated.
  To add/change one, edit the CSV and run `python generate_code.py -i` (it rewrites the "auto-generated code" blocks).
- `Source/PushUI/`: SOURCE's page on the Push when it plays in Shepherd (`SourcePushPage.h`) and Shepherd's helper
  for it (`client/ShepherdPushUI.h`, `PushUIProtocol.h`: copies of Shepherd's, MIT). See DEVELOPERS.md, "Page on the
  Push in Shepherd".
- `Source/UI/`: native editor. `NativeEditor` (header, tabs, General tab), `SoundEditorComponent` (sound parameters and
  the Modulators list with scopes and, below it, the MIDI CC mappings section), `SoundListComponent`, `SearchPanel` +
  `SoundMapComponent`, `FxPanel`, `SettingsPanel` (iPad: audio/MIDI and Link), `SourceLookAndFeel.h` (colours, cards,
  icon buttons, bar sliders: `SourceControls::makeBar`).
- `Tests/`: JUCE unit tests (one executable, `SourceSamplerTests`). `SamplerRenderTests.cpp` renders audio through the
  real synth with a generated sine file; `HelpersTests.cpp` covers pure helpers.
- `3rdParty/`: submodules (JUCE, signalsmith-stretch, link, ...). `Builds/` and `SourceSampler.jucer` are legacy.

## Build and test (macOS)

```
git submodule update --init --recursive
cp SourceSampler/Source/api_key.example.h SourceSampler/Source/api_key.h   # Freesound API key and client ID (gitignored)

cd SourceSampler
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug          # once
cmake --build build --target SourceSamplerTests SourceSampler_Standalone
./build/SourceSamplerTests_artefacts/Debug/SourceSamplerTests  # ends with "ALL TESTS PASSED"
```

- Release build + tests + install of AU/VST3/app: `./build_and_install.sh`.
- ThreadSanitizer build dir: `build-tsan` (see `DEVELOPERS.md` for the flags). Run it after threading changes.
- iPad: `./build_ios.sh --simulator --install` (booted simulator) or
  `TEAM_ID=<team id> ./build_ios.sh --device --install` (connected or network-paired iPad). `MULTICAST=1` adds the
  multicast entitlement Link needs on a real iPad (requires Apple approval). Ask the user for the team ID.
- Linux/Windows: `linux/build_linux.sh`, `linux/build_in_docker.sh`, `windows/build_windows.sh`; CI builds them in
  `.github/workflows/linux-release.yml`. Releases: `make_release.sh` (see `DEVELOPERS.md`).
- Scripts must run on macOS's bash 3.2 (no `mapfile`, careful with empty arrays).

## Checking UI changes

- Debug standalone hooks (env vars, see `NativeEditor.cpp`): `SOURCE_DEBUG_SNAPSHOT=<png>` renders the editor to a
  PNG (with `_SIZE=WxH`, `_SCALE`, `_DELAY`), `SOURCE_DEBUG_TAB`, `SOURCE_DEBUG_LOAD_PRESET`, `SOURCE_DEBUG_ACTIONS`
  (run action messages), `SOURCE_DEBUG_ADD_FILE`, `SOURCE_DEBUG_SEARCH` (`SOURCE_DEBUG_SEARCH_SELECT=<n>` selects the first n results), `SOURCE_DEBUG_SETTINGS_TAB=1`,
  `SOURCE_DEBUG_EDIT_NOTES=<n>` (snapshot with the note editor of sound n), `SOURCE_DEBUG_MACROS=1|2` (demo macro mappings, also to effects parameters, and learn mode; 2 also shows the "can't be assigned" message; 3 maps macros to many parameters and sounds), `SOURCE_DEBUG_MACRO_MAPPINGS=<n>` (renders macro n's mappings popup to `<snapshot>-mappings.png`).
  `SOURCE_DEBUG_MODULATION=1` (modulators on the first sound, played: dots at the modulated values on the knobs and sliders; the pan LFO is free running),
  `SOURCE_DEBUG_HIDE=macros,keyboard` (hides those sections, not saved).
- The iPad simulator works well for interactive checks (landscape only; the app autosaves its session, so state
  survives reinstalls).

## Architecture rules (important)

- **State**: everything persistent lives in the `ValueTree` (`SourceSampler::state`: global settings, `PRESET`, its
  `SOUND`s with `SOUND_SAMPLE`, `MIDI_CC_MAPPING` and `MODULATOR` children, and `FX_MACRO_MAPPING`s, macros mapped to effects
  parameters, see `FxMacroTargets.h`; old `MPE_MAPPING` children are dropped on load). Presets are this tree saved
  as XML; keep the format backwards compatible (new properties need defaults; old presets from the hardware unit must
  still load).
- **Actions**: UIs (native, web, Python, hardware) change the sampler only through action messages
  (`"/action_name:arg1;arg2;..."`, constants in `defines_source.h`, handled in `SourceSampler::actionListenerCallback`).
  Add new arguments at the end and give missing ones defaults. Document new actions in `DEVELOPERS.md`.
- **Threads**: the state is only modified on the message thread. The audio thread never allocates, locks (only
  try-locks spin locks) or reads `CachedValue`s that the message thread writes without a copy: it uses snapshots
  (see `copyMpeMappings`/`copyModulators`) and atomics. Background work (loading, downloads, queries, stretching)
  posts results back to the message thread. The UI reads voice state only through atomics published by the voices
  (`getPublishedState`, modulator history, envelopes, the signal before the filter) via `SourceSampler::getVoicesInfo`/`forEachVoicePlayingSound`.
- **Modulation**: MIDI CC mappings set the sound's parameter value (all notes, saved in the preset; shown in their own
  section). Modulators (LFO/ADSR/steps/pressure/velocity/mod wheel, and slide/glide, MPE only) add an offset in the parameter's
  normalised range per voice (min = max = 0 means none). The filter cutoff is modulated in octaves
  (`SourceHelpers::isOctaveScaleParameter`: offsets multiply it, mapping values are on a log scale). Pressure is poly
  aftertouch, channel pressure or MPE pressure; velocity is also the MPE strike. Velocity and
  pressure only act through modulators (old `mod2*`/`vel2*` parameters, "aftertouch" modulators and MPE mappings are
  converted or dropped when presets load, see `convertLegacyModulationParameters`). Modulators and MIDI CC mappings
  have a limit of 16 each per sound and target the float `midiCCenabled` parameters or settings of the sound's
  other modulators (`ModulationTargets.h`: `modulator:<uuid>:<setting>`; chains use the previous chunk's outputs). Voices of sounds with modulators
  render in 32-sample chunks. Free-running LFOs keep one phase per sound (`SourceSound::getFreeRunningLfoSignal`, audio
  thread) that follows the synth's sample clock. Muted sounds keep playing silently.
- **Tempo**: synced LFOs/steps and FX rates use `SourceSamplerSynthesiser::getCurrentBpm()` (and `SourceFxChain::setTempo`),
  set every block by the processor. Synced free-running LFOs use the synth's beat clock (`getBeatAtTime`), aligned by
  the processor with the host's song position or the Link beat (`setCurrentBeatPosition`).

## Working conventions

- Add tests for engine changes (`Tests/`), run the full test executable before committing, and build the other
  affected targets (AU/VST3 for processor changes, the iPad build for `SOURCE_LINK`/iOS code).
- Work directly on `master` (feature branches are not needed, use one only for large or risky changes or when the user asks). Commit there, but push only when the user asks.
- Never commit `api_key.h`, tokens or other secrets. Never set GitHub secrets yourself (the user does it).
- Keep `DEVELOPERS.md` (and `README.md` for user-visible features) in sync with changes.
- Licensing: Link is GPL (fine for builds made from source; not App Store compatible as is).
