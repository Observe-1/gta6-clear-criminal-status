# Clearer Criminal Profile (`gta6-clear-criminal-status`)

A lightweight, configurable native **VISE `.asi` plugin** for **Grand Theft Auto VI (1.0.2.1 Xbox Series / VODKA)** that makes the **Professional** Criminal Profile icon instantly distinguishable from **Hardened**—even in peripheral vision or colorblind viewing—by patching Scaleform GFx vector sprites **in memory at load time**.

- **Zero RPF replacement** — never modifies `game\data.rpf` and does not require a 481 MB `mods\g\data.rpf` copy.
- **Fully configurable via `settings.json`** — switch between 4 built-in presets or specify any custom hex palette, diamond pip colors, and border stroke width.
- **Zero runtime overhead** — patches `hud.gfx`, `generic_movie.gfx`, and `map_scripted_movie.gfx` once when Scaleform reads them.
- **Preserves vanilla art & animations** — keeps the exact line weight, upward head-nod animation, `DoABC` bytecode, `input_icons.gfx` (TrueKeys), and every other tier (Violent, Psycho, Irredeemable) untouched.

---

## Previews

### All Variants Comparison
HUD idle, Menu/Map badge, Pop-Up Emoji, and real 40 px HUD scale:

![Comparison of all Clearer Criminal Profile variants](previews/comparison_all_variants.png)

### Visibility Across Vice City Backgrounds
Contrast over Vice City Sky, Sunny Beach, Neon Night, and Dark Pause UI:

![Visibility across bright and neon backgrounds](previews/visibility_backgrounds.png)

### Colorblind Simulation
Normal, Protanopia, Deuteranopia, Tritanopia, and Grayscale simulation (Machado et al. 2009):

![Colorblind simulation comparison](previews/colorblind_simulation.png)

### Upward Head-Nod Animation Preservation
Frame strip confirming the diamond checkmark badge tracks cleanly with zero wobble:

![Upward head-nod animation frames](previews/animation_nod_frames.png)

---

## Presets

| Preset (`settings.json`) | Name | Professional Palette | Hardened Palette | Silhouette & Border |
|---|---|---|---|---|
| `color_only` | **Color-Only (Purist)** | Ice Blue `#38BDF8` / `#0284C7` horns | Vanilla | Vanilla exact |
| `color_plus_pip` | **Color + Micro-Pip (Recommended)** | Ice Blue `#38BDF8` / `#0284C7` horns | Vanilla | Bottom-right diamond checkmark pip, ice-white crest highlight, crisp `#0B1220` border |
| `colorblind_okabe_ito` | **Colorblind High-Contrast** | Okabe-Ito Sky Blue `#56B4E9` / `#0072B2` | Okabe-Ito Vermilion `#E87A2B` / `#D55E00` | Checkmark diamond pip on Professional + thicker `#090D16` border on both |
| `emerald_green` | **Emerald Green + Micro-Pip** | Emerald `#34D399` / `#059669` horns | Vanilla | Bottom-right diamond checkmark pip, mint crest highlight, crisp `#062019` border |
| `custom` | **Custom Hex Palette** | Your hex values | Your hex values | Your pip & border config |

---

## Installation

Requires **VODKA** with **VISE ABI 1.6+** (tested against VISE `0.9.1` / ABI `1.10`).

### Option 1 — Quick Script
```powershell
.\Install-Plugin.ps1
```

### Option 2 — Manual Copy
1. Copy `dist\ClearerCriminalProfile.asi` to:
   ```text
   %LOCALAPPDATA%\VODKA\plugins\ClearerCriminalProfile.asi
   ```
2. Copy `settings.example.json` to (optional — auto-created on first launch if omitted):
   ```text
   %LOCALAPPDATA%\VODKA\plugins\ClearerCriminalProfile\settings.json
   ```

To uninstall, delete `%LOCALAPPDATA%\VODKA\plugins\ClearerCriminalProfile.asi` (or run `.\Install-Plugin.ps1 -Uninstall`). Safe to install, change presets, or remove mid-playthrough.

---

## Configuration (`settings.json`)

Default configuration (auto-generated at `plugins\ClearerCriminalProfile\settings.json`):

```json
{
  "enabled": true,
  "preset": "color_plus_pip",
  "available_presets": [
    "color_only",
    "color_plus_pip",
    "colorblind_okabe_ito",
    "emerald_green",
    "custom"
  ],
  "professional_colors": {
    "override_preset": false,
    "face_hex": "#38BDF8",
    "highlight_hex": "#BAE6FD",
    "mid_highlight_hex": "#7DD3FC",
    "horns_hex": "#0284C7",
    "rim_hex": "#0369A1"
  },
  "hardened_colors": {
    "override_preset": false,
    "face_hex": "#E87A2B",
    "highlight_hex": "#F5A66C",
    "horns_hex": "#D55E00",
    "rim_hex": "#9B4100",
    "stroke_px": 0.0
  },
  "pip": {
    "override_preset": false,
    "enabled": true,
    "badge_bg_hex": "#0B1220",
    "badge_rim_hex": "#38BDF8",
    "check_fg_hex": "#F0F9FF"
  },
  "border": {
    "override_preset": false,
    "enabled": true,
    "color_hex": "#0B1220",
    "stroke_px": 2.8,
    "crest_highlight_enabled": true,
    "crest_highlight_hex": "#E0F2FE",
    "crest_highlight_alpha": 200
  },
  "debug_log": false
}
```

- Set `"preset"` to any of `color_only`, `color_plus_pip`, `colorblind_okabe_ito`, `emerald_green`, or `custom`.
- Set `"override_preset": true` on any individual section (or `"preset": "custom"`) to apply your own hex colors, pip toggle, or stroke width.
- Restart the game to apply icon style changes (GFx movies are patched when Scaleform loads them).

---

## Building from Source

Requires LLVM-MinGW (`clang++` on `PATH`, targeting `x86_64-w64-mingw32` UCRT).

```powershell
.\build.ps1
```

This compiles `dist\ClearerCriminalProfile.asi`, inspects its PE exports (`vise_plugin_init`, `vise_plugin_shutdown`) and DLL imports, and runs the offline test suite (`tests\test_patcher.cpp`) covering `PatchedMemoryFile` ABI/refcounting, `settings.json` parsing, unrelated GFx safety, custom palettes, and exact byte-for-byte parity across all 4 presets × 3 GFx movies.

---

## How It Works

1. On startup, the plugin verifies the matched GTA VI `1.0.2.1` image (`COFF TimeDateStamp = 0x6AF783D4`) and installs a prologue-checked hook via VISE's `register_hook` (ABI 1.6) on Scaleform's SWF/GFx header reader (`RVA 0x01B93640`).
2. Whenever Scaleform loads a GFx file, the hook checks the 8-byte header (`GFX*` + file length / path) for `hud.gfx`, `generic_movie.gfx`, and `map_scripted_movie.gfx`. All other movies (including `input_icons.gfx` used by TrueKeys) pass straight through untouched.
3. For the 3 target movies, the plugin reads the uncompressed `GFX*` stream into memory, resolves the exact unshared Temperament symbols (`TemperamentComp_VIEW`, `BlipTemperament05_VIEW`, `BlipTemperament04_VIEW`, `BlipEmojiTemperamentPositive`, `BlipEmojiTemperamentVeryPositive`, `BlipEmojiTemperamentSmallNegative`), recolors and patches the unshared `DefineShape`/`DefineMorphShape` tags using exact-length SWF bitstream encoding, and hands Scaleform a refcounted `SF::MemoryFile`-compatible stream (`vtable` layout verified against `0x146638C00`).

> **Design Note:** Because the vanilla Criminal Profile icon is a circular horned face with no torso/collar/tie, the silhouette cue uses a crisp bottom-right **diamond badge with a checkmark**, an **upper-left specular crest highlight**, and a **darker outer border** rather than a collar/tie highlight.

## Verification Status

- Verified offline: clean C++20 LLVM-MinGW build, PE64 exports (`vise_plugin_init`, `vise_plugin_shutdown`), zero external non-system DLL dependencies, `PatchedMemoryFile` ABI & refcounting tests, `settings.json` parser tests, exact byte-for-byte match across all 4 presets × all 3 stock GFx movies (`generic_movie.gfx`, `hud.gfx`, `map_scripted_movie.gfx`), and unrelated `blip.gfx` left untouched.
- After launching GTA VI via VODKA, check `%LOCALAPPDATA%\VODKA\vise.log` for `[ClearerCriminalProfile]` lines confirming hook registration and `patched hud.gfx` / `generic_movie.gfx` / `map_scripted_movie.gfx`.

## License & Credits

- Uses the public VISE C ABI header (`include/vise.h`, MIT license from `VISE`).
- Original vanilla-first UI mod concept by Observe-1.
