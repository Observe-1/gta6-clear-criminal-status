# Clearer Criminal Profile (`gta6-clear-criminal-status`)

A lightweight, configurable native **VISE `.asi` plugin** for **Grand Theft Auto VI (1.0.2.1 Xbox Series / VODKA)** that:

1. **v0.1 — Distinct Professional Icon:** Separates the **Professional** Criminal Profile icon from **Hardened** at a glance by patching Scaleform GFx vector sprites **in memory at load time** (Ice Blue `#38BDF8`, optional Emerald `#34D399`, Okabe-Ito colorblind high-contrast, bottom-right diamond checkmark pip, and crisp border stroke).
2. **v0.2 — Faded Reason Overlay:** Every time the Criminal Profile icon appears (automatic shift/event pop-up or holding **D-pad Right**), displays a **small list in faded text** right above the bottom-right icon explaining *why* that icon appeared.

- **Zero RPF replacement** — never modifies `game\data.rpf` and needs no 481 MB `mods\g\data.rpf` copy.
- **Fully configurable via `settings.json`** — live hot-reload for overlay settings & custom `reason_labels` every 2 seconds.
- **Preserves vanilla art & animations** — keeps exact line weight, upward head-nod animation, `DoABC` bytecode, `input_icons.gfx` (TrueKeys), and every other tier (Violent, Psycho, Irredeemable) untouched.

---

## Previews

### v0.2 Faded Reason Overlay
Displays faded recent factors right above GTA VI's bottom-right Criminal Profile icon on automatic notifications and D-pad Right holds:

![v0.2 faded reason overlay preview](previews/v02_reason_overlay_preview.png)

### All Icon Variants Comparison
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

## Icon Presets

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
*(Pass `-ForceOverwriteSettings` when upgrading from v0.1 to add the new `reason_overlay` block to an existing `settings.json`.)*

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
  "reason_overlay": {
    "enabled": true,
    "duration_seconds": 4.5,
    "fade_in_seconds": 0.22,
    "fade_out_seconds": 1.25,
    "opacity": 0.72,
    "max_lines": 4,
    "position": "bottom_right",
    "offset_x": 38.0,
    "offset_y": 148.0,
    "font_size_px": 14.5,
    "show_tier_header": true,
    "show_delta_sign": true,
    "show_age_seconds": false,
    "show_on_manual_check": true,
    "manual_check_hold_ms": 220,
    "manual_check_vk": 0,
    "show_backdrop": true,
    "backdrop_opacity": 0.46,
    "show_raw_hash": false
  },
  "reason_labels": {},
  "debug_log": false
}
```

### Tips
- **Presets & custom icons:** Set `"preset"` to any listed preset, or set `"override_preset": true` on any section / `"preset": "custom"`. Restart the game to re-patch GFx icons.
- **Reason overlay (live hot-reload!):** Edits to `reason_overlay` and `reason_labels` reload automatically within 2 seconds in-game.
- **Position:** Supports `"bottom_right"` (default, matches GTA VI's Criminal Profile icon), `"bottom_left"`, `"top_right"`, and `"top_left"`.
- **Keyboard check:** Set `"manual_check_vk"` to a Windows virtual-key code (e.g., `75` for `K`) if you play without a controller and want a hotkey alongside holding D-pad Right.
- **Custom hash labels:** Set `"debug_log": true` and `"show_raw_hash": true` to log unseen engine `reason_hash` IDs to `vise.log`, then map them cleanly in `"reason_labels"`, e.g.:
  ```json
  "reason_labels": {
    "0x12345678": "Spared fleeing witness"
  }
  ```

---

## Building from Source

Requires LLVM-MinGW (`clang++` on `PATH`, targeting `x86_64-w64-mingw32` UCRT).

```powershell
.\build.ps1
```

This compiles `dist\ClearerCriminalProfile.asi`, inspects its PE exports (`vise_plugin_init`, `vise_plugin_shutdown`) and DLL imports, and runs the offline test suite (`tests\test_patcher.cpp`) covering `PatchedMemoryFile` ABI/refcounting, JSON parsing, v0.2 `ReasonTracker` correlation & fade envelope, custom `reason_labels`, unrelated GFx safety, custom palettes, and exact byte-for-byte parity across all 4 presets × 3 GFx movies.

---

## How It Works

### In-Memory Icon Replacer (v0.1+)
1. Verifies GTA VI `1.0.2.1` (`COFF TimeDateStamp = 0x6AF783D4`) and hooks Scaleform's SWF/GFx header reader (`RVA 0x01B93640`) via VISE's prologue-checked `register_hook` (ABI 1.6).
2. Passes every non-target `.gfx` (including `input_icons.gfx` used by TrueKeys) straight through untouched.
3. For `hud.gfx`, `generic_movie.gfx`, and `map_scripted_movie.gfx`, reads the uncompressed `GFX*` stream into memory, patches only unshared Temperament shapes (`DefineShape2/3` and `DefineMorphShape1/2`) using exact-length SWF bitstream encoding, and passes Scaleform a refcounted `SF::MemoryFile`-compatible stream (`vtable` verified at `0x146638C00`).

### Faded Reason Overlay (v0.2)
1. Hooks three verified Temperament engine points (non-fatal if another plugin already claimed one):
   - `TEMP_DELTA_CORE` (`RVA 0x02848910`) — captures every delta, `reason_hash`, before/after value, and condition.
   - `TEMP_UI_TRIGGER` (`RVA 0x05B679B0`) — fires right when the game pushes the HUD icon notification (skips silent `0x943FC5F5`).
   - `TEMP_EVT_CTOR` (`RVA 0x05CC9FE0`) — catches condition-based `CEventStoryCharacterTemperamentChanged` (`0x22E`) events.
2. Samples lightweight read-only natives at ~4 Hz on the script tick thread (`wanted_level`, `witnesses_active`, `law_aware`, `shooting`, `melee`, `stolen_vehicle`, `WAS_PED_KILLED_BY_STEALTH` / `TAKEDOWN`, and Temperament value/level/condition) to correlate unlabeled engine hashes into crisp human-readable factors.
3. Polls `System32\xinput1_4.dll` (`XInputGetState`) for **D-pad Right** hold (bypassing proxy `xinput1_4.dll`) so manual profile checks also display the faded reason list.
4. Renders via VISE's DX12 `register_hud` API (`draw_text_px` / `measure_text_px` with ABI 1.4 fallback, plus subtle horizontal `draw_rect_gradient` backdrop and thin tier-colored accent bar).

> **Design Note:** Because the vanilla Criminal Profile icon is a circular horned face with no torso/collar/tie, the silhouette cue uses a crisp bottom-right **diamond badge with a checkmark**, an **upper-left specular crest highlight**, and a **darker outer border** rather than a collar/tie highlight.

## Releases

- **`v0.1.0`** — Native VISE `.asi` icon replacer + `settings.json` + preview sheets.
- **`v0.2.0`** — Adds faded reason-text overlay on automatic icon pop-ups and D-pad Right holds, live hot-reload, and `reason_labels` hash overrides.

## Verification Status

- Verified offline: clean C++20 LLVM-MinGW build, PE64 exports (`vise_plugin_init`, `vise_plugin_shutdown`), zero non-system DLL dependencies (`KERNEL32.dll`, `USER32.dll`, UCRT), `PatchedMemoryFile` ABI/refcount tests, `ReasonTracker` correlation/fade/override tests, `settings.json` parser tests, exact byte-for-byte match across all 4 presets × all 3 stock GFx movies, and unrelated `blip.gfx` untouched.
- After launching GTA VI via VODKA, check `%LOCALAPPDATA%\VODKA\vise.log` for `[ClearerCriminalProfile]` lines confirming `icon_hook=ok`, `reason_hooks=[...]`, `overlay=ok`, and `patched hud.gfx` / `generic_movie.gfx` / `map_scripted_movie.gfx`.

## License & Credits

- Uses the public VISE C ABI header (`include/vise.h`, MIT license from `VISE`).
- Original vanilla-first UI mod concept by Observe-1.
