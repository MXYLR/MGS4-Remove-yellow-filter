# MGS4NoYellowFilter

[中文说明](README.md) | **English**

An ASI plugin for *Metal Gear Solid 4: Guns of the Patriots — Master Collection* (PC, Steam appid 2492670) that removes the yellow colour grade applied by the game's post-process filter, clears the stale garbage bars left in the letterbox margins on 16:10 (and other non-16:9) displays, neutralises the warm/sepia colour cast baked into the pixels of the pre-rendered story cutscene FMVs (4K BK2, since v3.1), and restores saturation on both the realtime filter and the cutscene grade to the source picture's own level for a natural look (since v3.2; tightened to source saturation in v3.2.1).

- Source: [src/main.cpp](src/main.cpp)
- Full parameter and offset reference: [PARAMETERS.md](PARAMETERS.md) (Chinese)
- Offline grade simulation tool: [tools/tune_grade.py](tools/tune_grade.py)
- Before/after comparison preview: [docs/tune_final_compare.png](docs/tune_final_compare.png)

## Download

- **Release page (recommended)**: <https://github.com/MXYLR/MGS4-Remove-yellow-filter/releases/latest>
- **Direct download of the v3.2.1 plugin**: <https://github.com/MXYLR/MGS4-Remove-yellow-filter/releases/download/v3.2.1/MGS4NoYellowFilter.asi>
- Older v3.2.0 (saturation ×1.15, overly vivid): <https://github.com/MXYLR/MGS4-Remove-yellow-filter/releases/download/v3.2.0/MGS4NoYellowFilter.asi>
- Older v3.1.0 (no saturation adjustment): <https://github.com/MXYLR/MGS4-Remove-yellow-filter/releases/download/v3.1.0/MGS4NoYellowFilter.asi>
- Older v3.0.0 (no cutscene de-yellowing): <https://github.com/MXYLR/MGS4-Remove-yellow-filter/releases/download/v3.0.0/MGS4NoYellowFilter.asi>
- Prebuilt file in the repository: [build/MGS4NoYellowFilter.asi](build/MGS4NoYellowFilter.asi) (identical to the v3.2.1 Release asset, MD5 `21a451d50db76c0179d7af117dc4d434`)

## Installation

**No extra tools are required, and no original game files are modified** — the plugin is a single `.asi` loaded at startup by the Ultimate ASI Loader that ships with the game (`MGS4\winmm.dll`). All changes happen in memory at runtime.

1. **Fully exit the game.** If it is running, quit normally and make sure `mgs4.exe` is no longer present in Task Manager. The plugin is only loaded when the process starts, so a restart is required.
2. **Locate the game folder.** In Steam: Library → right-click *METAL GEAR SOLID 4* → Manage → Browse local files, then open the `MGS4\` subfolder (it contains `mgs4.exe` and `winmm.dll`).
3. **Install the plugin.** Copy `MGS4NoYellowFilter.asi` into `MGS4\scripts\`. If the `scripts` folder does not exist, create it. The final layout should look like this:

   ```
   METAL GEAR SOLID 4\
   └─ MGS4\
      ├─ mgs4.exe
      ├─ winmm.dll                 (Ultimate ASI Loader, shipped with the game)
      └─ scripts\
         └─ MGS4NoYellowFilter.asi
   ```

4. **Launch the game from Steam as usual.** No launch options or additional downloads are needed. The Steam overlay (FPS counter, screenshots, etc.) works whether it is enabled or not.
5. **(Optional) Confirm the plugin loaded.** After launch, `MGS4\scripts\MGS4NoYellowFilter.log` is created. A healthy log contains:

   ```
   hook installed at mgs4.exe+0x7a2e90
   Present call site hook installed at mgs4.exe+0x562fd2
   FMV frame thunk hook installed at mgs4.exe+0x2d4a70
   FMV BinkOpen/BinkClose pointer hooks installed
   letterbox margins cleared: backbuffer 1920x1200
   noise_filter bypassed: active shader forced to col_filter
   ```

   When a story cutscene starts the log also shows `FMV open: d3272_pdm.bk2 (flags 0x0) -> graded` and `FMV grade active: d3272_pdm 3840x2160 (mean Y=… Cr=… Cb=…)`; non-story videos (commercials, credits, etc.) are logged as `-> untouched`.

   (The resolution in the `letterbox margins cleared` line depends on your display settings. If the log shows `bytes mismatch`, `hook not installed` or `FMV frame thunk hook failed`, the game build does not match the plugin's offsets and the plugin needs an update.)

6. **Uninstall.** Delete `MGS4\scripts\MGS4NoYellowFilter.asi` (and optionally `MGS4NoYellowFilter.log`) and restart the game; everything returns to stock.

Troubleshooting:

- Installed but no effect → almost always the game was not fully restarted, or the file was placed in the wrong folder (it must be `MGS4\scripts\`, not the game root).
- Text or numbers inside the top/bottom bars → those are drawn by an external FPS/GPU overlay, not garbage; the plugin only clears stale game frames left in the margins.
- Colour balance not to your taste → see "Changing the grade" below; four floats are all it takes.

## What it does

1. **Grade replacement (`col_filter`)**
   MGS4's full-screen filter has two pixel-shader variants: `dmapack_col_filter` and `noise_filter` (the latter adds a 2D LUT that is not controlled by CB0; the title/attract path selects it, leaving a lime-green cast even with neutral CB0 values). After the filter object's per-frame update (`mgs4.exe+0x7a2e90`) returns, the plugin:

   - overwrites the grading constants in constant buffer CB0 (`obj+0x310`) with a cooled neutral grade that lowers red gain and boosts blue gain (see below);
   - forces the active-shader pointer (`obj+0x3e8`) to `col_filter` (`obj+0x2e8`), bypassing the `noise_filter` LUT;
   - leaves CB0 fade colour/weight (`cb[20..23]`) and vignette (`cb[24..25]`) at the game's original values, so story fades, vignette, HUD and the rest keep working normally.

2. **Letterbox margin cleanup (`ClearView`)**
   The engine composites the 16:9 picture into a centred band of a back buffer sized to the display aspect ratio (for example y=60..1139 on 1920x1200) but never clears the rows outside that band, which show stale content as garbage bars above and below the picture. The plugin detours the engine's own Present call site (`mgs4.exe+0x562fd2`) inline and clears the areas outside the band to black with `ID3D11DeviceContext1::ClearView` right before Present. **The DXGI swap-chain vtable is deliberately left untouched** — hooking it recursed with the Steam overlay's Present hook and overflowed the stack at launch.

3. **Cutscene de-yellowing (FMV, new in v3.1, source saturation since v3.2)**
   Story cutscenes are pre-rendered 4K Bink2 (`.bk2`) videos whose warm yellow/sepia look is baked directly into the pixels; they never pass through the `col_filter` shader (which is why some cutscenes still looked yellow with v3.0.0). The plugin hooks the engine's Bink frame upload entry (`mgs4.exe+0x2d4a70`) and applies an adaptive white balance to the Y/Cr/Cb planes frame by frame, right before they are uploaded to the GPU:

   - only story cutscene videos are processed: file names `d<digits>….bk2` not ending in `_mv.bk2`, i.e. the five files `d3272_pdm`, `d3274_pdm`, `d4030_pdm`, `d5120_24d`, `d5130_pdm` under `MGS4\ww\BK2\BK2\`; commercials (`L*_CM_*`), the short `*_mv` clips, the credits (`logan_Video1`) and the rest stay untouched;
   - each frame's Y/Cr/Cb means give a grey-world diagonal RGB gain that neutralises the mean colour while preserving luminance (white balance first), followed by the shared saturation setting (`kFmvDesat = 0.10 − kSatBoost = 0.0`, which cancels Grade C's original 10% desaturation so saturation matches the pre-filter source picture; greys stay grey); adjusting saturation after white balance keeps the post-grade mean neutral on warm frames;
   - the warm-cast correction applies to warm frames only: warmth = `128 − meanCb`, fading in linearly between 0 and 4, and the gain ratio (log spread) is capped at Grade C's `ln(1.52/0.81)=0.63` so scenes are never over-corrected; cool/green-tinted frames get no white balance and no saturation change (with `kSatBoost = 0.10` the matrix is the identity, so they pass through unchanged);
   - the kernel is AVX2 (SSE2 fallback) and runs on a small worker pool (4 horizontal stripes in parallel); about 2.2 ms per 4K frame measured on this machine.

4. **Saturation restore (new in v3.2, tightened to a natural look in v3.2.1)**
   The game's original filter applies 10% desaturation (`desat = 0.10`), which leaves the picture looking grey. The plugin cancels it with a single shared constant `kSatBoost` (see [src/main.cpp](src/main.cpp)): `col_filter`'s `cb[3] = 0.10 − kSatBoost` and the FMV `kFmvDesat = 0.10 − kSatBoost`; a negative `desat` in the shader scales chroma around luma `0.59r + 0.30g + 0.11b` (the weights sum to 1, so greys are unchanged). **v3.2.1 uses `kSatBoost = 0.10`, so both paths have `desat = 0.0`: saturation is exactly the pre-filter source's own — nothing is exaggerated and the look is natural** (v3.2.0's `0.25` scaled chroma by 1.15 and looked overly vivid; retired). Only the realtime filter's CB0 and the story FMV grade matrix are affected; non-story videos, HUD, fades and vignette are untouched. For more vivid colours raise `kSatBoost` (`0.15` = ×1.05, `0.25` = ×1.15); below `0.10` is greyer than the source (`0` = v3.1's 10% desaturation).

## Current grade (Grade C)

| CB0 slot | Meaning | Value |
|---|---|---|
| `cb[0..3]` | R/G/B gain, desaturation | `0.81, 0.895, 1.52, 0.00` (`0.00 = 0.10 − kSatBoost`, saturation = source) |
| `cb[4..7]` | contrast, brightness | `1.0, 0.0` |
| `cb[8..11]` | clamp min | `0, 0, 0` |
| `cb[12..15]` | clamp max | `1, 1, 1` |

The complete offset table, shader math, grade history and candidates are in [PARAMETERS.md](PARAMETERS.md) (Chinese).

## Cutscene grade parameters (FMV, new in v3.1, updated in v3.2)

| Source constant | Meaning | Value |
|---|---|---|
| `kFmvStrength` | strength (0 = off, 1 = full estimated gain) | `1.0` |
| `kFmvWarmLo` / `kFmvWarmHi` | warmth `128 − meanCb` fade-in range | `0.0` / `4.0` |
| `kFmvMaxLogSpread` | cap on RGB gain log-spread (= ln(1.52/0.81), same as Grade C) | `0.63` |
| `kFmvDesat` | desaturation weight (since v3.2 = `0.10 − kSatBoost`; `0` = source saturation, negative = boost) | `0.0` |
| `kFmvMinMean` | near-black frame guard (mean floor) | `4.0` |
| `kSatBoost` | saturation restore amount (shared by realtime filter and FMV; `0.10` = source saturation, `0.25` = +15%, `0` = v3.1's 10% desaturation) | `0.10` |

- Warm frames are white-balanced first (saturation unchanged), so the RGB mean stays neutral: offline measurements include `d5130_pdm` frame 12303 red/blue 1.93 → 1.03, `d3272_pdm` frame 924 1.21 → 1.00, `d5120_24d` frame 3000 1.65 → 1.00 (green/red also lands around 0.99–1.00); `d4030_pdm` frame 896 is extremely warm with its gain capped by the spread limit, red/blue 2.40 → 1.29.
- Cool/teal shots (several in `d5130_pdm`) get no white balance and no saturation change and pass through unchanged (e.g. frame 902 red/blue 0.618 and green/red 1.408 stay the same).
- Known limitation: HUD/subtitle colours baked into the FMV picture (e.g. the orange HUD in `d4030_pdm`) are pixel data and get cooled along with the rest of the frame (become pale/pinkish). Non-story videos are not modified at all.
- Offsets, formulas and offline statistics are in [PARAMETERS.md](PARAMETERS.md) section 4 (Chinese).

## Changing the grade / building from source

To change the grade, edit `kSatBoost` (saturation restore amount, default `0.10` = source saturation, shared by the realtime filter and cutscene FMV), the first three gain floats in `NeutralizeGrade` (in-game filter) or the `kFmv*` constants (cutscene FMV) in [src/main.cpp](src/main.cpp), rebuild, and restart the game.

Building requires Visual Studio 2022 Build Tools (MSVC x64). Run from a regular cmd prompt:

```bat
build.bat
```

This produces `build\MGS4NoYellowFilter.asi` (x64 DLL, statically linked CRT, links `kernel32.lib d3d11.lib dxgi.lib user32.lib`). `build.bat` does not copy the file into the game folder; copy it to `MGS4\scripts\` manually.

## Status notes

- The current parameters are Grade C, chosen offline from an exact model of the shader math and preview comparisons on existing captures, after the previous Grade B drew feedback that "the picture is still very yellow". **Grade C has not yet been verified in-game** (game launches for testing were avoided on purpose).
- Simulated blue/red ratio: title 0.53 → 1.04, gameplay 0.37–0.39 → 0.80–0.83, menu 0.56 → 1.12. In bright areas the blue channel clips for roughly 6–8% of pixels on the title/menu (slightly cool highlights).
- The pre-filter Act 1 desert scene is itself warm, and the HUD is natively yellow-orange and drawn after the filter; neither is affected by this plugin.
- The v3.1 cutscene FMV grade was verified offline on real Bink2-decoded 4K/ultrawide frames — 20 sampled frames from each of the five story movies (plus 1 extra frame for `d5130_pdm`, 101 frames in total): SSE2, AVX2 and the threaded path match a float64 reference implementation to within 1 LSB per byte, and the AVX2 4-stripe path takes about 2.2 ms per 4K frame (about 1.1 ms for the 3840×1088 ultrawide frames). **It has not yet been verified in-game either** (game launches for testing were avoided on purpose); the runtime hooks (inline patch of the frame-upload thunk and replacement of the BinkOpen/BinkClose pointer-table slots) rest on static reverse engineering of `mgs4.exe` and `bink2w64.dll` plus read-only memory checks.
- Note: the yellow look of the cutscenes is the artistic colour grade of the pre-rendered videos themselves (not the runtime filter); this plugin neutralises it as requested. Users who prefer the original sepia look can set `kFmvStrength=0` or lower it.
- v3.2.1 saturation restore (`kSatBoost = 0.10`, `desat = 0.0` on both paths = source saturation), verified offline: on the realtime path, re-grading the pre-filter input reconstructed from the Grade C captures in `docs/tune_final_compare.png` raises mean HSV saturation to 0.252 (title, from 0.216), 0.346/0.320 (gameplay, from 0.267/0.257) and 0.216 (menu, from 0.200) — between v3.1 and the overly vivid v3.2.0, matching the pre-filter picture's own saturation; on the cutscene FMV path, real decoded 4K/ultrawide frames match a float64 reference to ≤ 1 LSB (0 bytes off by more than 1) in about 2.1 ms per 4K frame (0.65 ms ultrawide), and cool frames pass through byte-identical. **Not verified in-game either** (game launches for testing were avoided on purpose).

## Credits and references

- https://github.com/cipherxof/MGS4-Debug — filter-disable hook point reference
- https://github.com/Gabarsolon/MGS4-Clarity-Fix — config/shader reference
- https://github.com/BevelTipDrip/MGS4-SSAA-AspectRatio-Enabler — AR-014/AR-015 garbage-bar analysis and the `ClearView` cleanup idea (thanks to BevelTipDrip)
- https://github.com/drbermejor/mgs4Ultra120 — ultrawide reference
- https://helixmod.blogspot.com/2026/09/metal-gear-solid-4-guns-of-patriots.html — geo-11 driver
- https://wiki.rpcs3.net/index.php?title=MGS4_DisableFilters_Notes — MGS4 filter notes
- https://game.watch.impress.co.jp/docs/20081203/3dmg4.htm — CEDEC 2008 MGS4 3D lecture (part 1)
- https://game.watch.impress.co.jp/docs/20081204/3dmg4.htm — CEDEC 2008 MGS4 3D lecture (part 2)
- Nexus Mods "MGS4 Clean Modern" (#2), "The Sun Will Rise" (#15)
