<div align="center">

# Clearer Criminal Profile

**Distinct HD Professional icons + faded reason overlay for Grand Theft Auto VI**

[![Version](https://img.shields.io/badge/version-v0.5.0-38BDF8?style=flat-square)](https://github.com/Observe-1/gta6-clear-criminal-status/releases)
[![Game Build](https://img.shields.io/badge/GTA%20VI-1.0.2.1-F97316?style=flat-square)](#compatibility)
[![Runners](https://img.shields.io/badge/VODKA%20%7C%20LarpMoreBetter-VISE%20ABI%201.6%2B-34D399?style=flat-square)](#compatibility)
[![Format](https://img.shields.io/badge/plugin-.asi%20%28in--memory%29-0F172A?style=flat-square)](#how-it-works)

![Clearer Criminal Profile v0.4 HD Vector Icons Lineup](previews/hd_icons_lineup.png)

</div>

---

## Why This Mod Exists

In vanilla **Grand Theft Auto VI**, the **Professional** (warm yellow) and **Hardened** (orange) Criminal Profile pop-up icons share nearly identical silhouettes and sit right next to each other on the warm color spectrum. During tense getaways or missions, it is easy to confuse them at a glance.

**Clearer Criminal Profile** fixes that cleanly—without cluttering your HUD or touching any game archive on disk:

- **Distinct HD Professional Icons** — Moves Professional off the warm yellow spectrum onto crisp **Ice Blue (`#38BDF8`)** (or optional **Emerald Green `#34D399`**), adds a sleek **16-arc circular checkmark badge** with soft shadow and subtle glass sheen, and upgrades the modified Scaleform vector shapes to **`DefineShape3` (full RGBA)** in memory with zero curve loss.
- **Faded Reason Overlay** — Whenever the Criminal Profile icon appears (automatic shift/event pop-up or holding **D-pad Right**), displays a small, unobtrusive list in faded text right above the bottom-right icon explaining why it appeared.
- **Configurable via `settings.json`** — Switch presets, customize every hex color, toggle the badge/border, switch between the HD circular badge and legacy diamond, or tune overlay timing, opacity, and labels.
- **Zero RPF Replacement** — Leaves `data.rpf` untouched. Patches `hud.gfx`, `generic_movie.gfx`, and `map_scripted_movie.gfx` once in RAM as Scaleform loads them.
- **Vanilla-First** — Preserves the upward head-nod animation, `DoABC` bytecode, `input_icons.gfx` (TrueKeys), **Hardened**, **Violent**, **Psycho**, and **Irredeemable**.

---

## Previews

### In-Game Example
Live in Grand Theft Auto VI — the Ice Blue **Professional** icon popping up on a bright sunlit Vice City bay during a `"Clean Getaway"` notification:

![In-game Clean Getaway popup with Ice Blue Professional icon](previews/ingame_clean_getaway.jpg)

### Side-by-Side Comparison Matrix
Rendered directly from the live C++ `DefineShape3` output (6×–8× supersampled) across HUD, Menu/Map badge, Pop-Up Emoji ring, and real 40 px HUD scale:

![Side-by-side comparison matrix](previews/comparison_all_variants.png)

### Faded Reason Overlay
Appears softly above GTA VI's bottom-right Criminal Profile icon on automatic notifications and D-pad Right holds:

![Faded reason overlay preview](previews/reason_overlay_preview.png)

### Upward Head-Nod Animation
Frame strip confirming the circular checkmark badge tracks cleanly with the vanilla head-nod animation:

![Upward head-nod animation frames](previews/animation_nod_frames.png)

---

## Presets

| Preset (`settings.json`) | Style | Professional Palette | Hardened | Silhouette & Rim |
|---|---|---|---|---|
| `color_only` | **Color-Only (Purist)** | Ice Blue `#38BDF8` / `#0284C7` horns | Vanilla | Fine `0.9 px` contour + subtle crest highlight |
| `color_plus_pip` *(default)* | **HD Ice Blue + Badge** | Ice Blue `#38BDF8` / `#0284C7` horns | Vanilla | 16-arc circular badge, glowing `#7DD3FC` rim, soft shadow, glass sheen, white check + `1.45 px` rim |
| `emerald_green` | **Emerald Green + Badge** | Emerald `#34D399` / `#059669` horns | Vanilla | 16-arc circular badge with `#6EE7B7` rim, mint crest highlight + `1.45 px` rim |
| `custom` | **Custom** | Your hex colors | Optional override | `"circle"` or `"diamond"` badge, custom stroke & colors |

---

## Installation

Just drop **`ClearerCriminalProfile.asi`** into your runner's `plugins` folder:

- **VODKA:** `%LOCALAPPDATA%\VODKA\plugins\`
- **LarpMoreBetter (LMB):** `<LarpMoreBetter>\bin\plugins\`

That's it. On first launch the plugin automatically enables the recommended **HD Ice Blue + Badge** preset and the **faded reason overlay** (creating `plugins\ClearerCriminalProfile\settings.json` with default settings).

### Optional: Customizing Settings

Only edit `plugins\ClearerCriminalProfile\settings.json` if you want to switch presets, customize hex colors, change the badge style, or tweak the overlay (see [Configuration](#configuration-settingsjson) below). You can also grab `settings.example.json` from the release if you prefer to configure it before launching.

### Optional: Install Script (from Source Checkout)

```powershell
.\Install-Plugin.ps1                   # deploys to both VODKA and LarpMoreBetter
.\Install-Plugin.ps1 -Target vodka     # VODKA only
.\Install-Plugin.ps1 -Target larp      # LarpMoreBetter only
```

Use `-ForceOverwriteSettings` when upgrading if you want to reset `settings.json` to the latest defaults.

### Uninstall

Delete `ClearerCriminalProfile.asi` from your `plugins` folder (or run `.\Install-Plugin.ps1 -Uninstall`). Safe to install, update, or remove mid-playthrough—saves are never touched.

---

## Configuration (`settings.json`)

Default file created at `plugins\ClearerCriminalProfile\settings.json`:

```json
{
  "enabled": true,
  "preset": "color_plus_pip",
  "available_presets": [
    "color_only",
    "color_plus_pip",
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
    "style": "circle",
    "badge_bg_hex": "#07111F",
    "badge_rim_hex": "#7DD3FC",
    "check_fg_hex": "#F8FAFC"
  },
  "border": {
    "override_preset": false,
    "enabled": true,
    "color_hex": "#08101E",
    "stroke_px": 1.45,
    "crest_highlight_enabled": true,
    "crest_highlight_hex": "#E0F2FE",
    "crest_highlight_alpha": 155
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

### Quick Tips
- **Changing icon styles:** Set `"preset"` to `color_only`, `color_plus_pip`, `emerald_green`, or `custom` (or set `"override_preset": true` on individual sections). Restart the game to re-patch GFx icons.
- **Badge shape:** Set `"pip": { "override_preset": true, "style": "diamond" }` if you prefer the angular diamond badge.
- **Live overlay hot-reload:** Changes to `reason_overlay`, `reason_labels`, and `debug_log` apply automatically within 2 seconds in-game.
- **Overlay corner:** `"position"` supports `bottom_right` (default), `bottom_left`, `top_right`, and `top_left`.
- **Keyboard check:** Set `"manual_check_vk"` to a Windows virtual-key code (e.g. `75` for `K`) to trigger the faded reason list from keyboard in addition to holding **D-pad Right**.
- **Naming engine hashes:** Enable `"debug_log": true` and `"show_raw_hash": true` to log unseen `reason_hash` IDs to `vise.log`, then map friendly names in `"reason_labels"`:
  ```json
  "reason_labels": {
    "0x12345678": "Spared fleeing witness"
  }
  ```

---

## Compatibility

- **Game Build:** Grand Theft Auto VI `1.0.2.1` (Xbox Series build, `COFF TimeDateStamp 0x6AF783D4`)
- **Runners:** **VODKA** and **LarpMoreBetter (LMB 0.8.1+)** with **VISE ABI 1.6+** (tested against VISE `0.9.1` / ABI `1.10`)
- **Compatible with:** Gameplay mods, weapon/combat mods, ReShade presets, audio mods, and **TrueKeys** (`input_icons.gfx` is never touched)
- **Potential conflicts:** Plugins that hook the exact same Scaleform header reader (`RVA 0x01B93640`). The three reason-tracking hooks are non-fatal if another plugin already owns them.

---

## How It Works

### In-Memory HD Icon Patcher
1. Installs a prologue-checked hook on Scaleform's SWF/GFx header reader (`RVA 0x01B93640`) via VISE `register_hook`.
2. Passes all unrelated `.gfx` files straight through untouched.
3. For `hud.gfx`, `generic_movie.gfx`, and `map_scripted_movie.gfx`, reads the uncompressed `GFX*` stream into memory, upgrades target unshared Temperament shapes from `DefineShape2` to **`DefineShape3` (full RGBA)** with zero curve simplification, updates `FileLength`, and hands Scaleform a refcounted `SF::MemoryFile`-compatible stream.

### Faded Reason Overlay
1. Hooks `TEMP_DELTA_CORE` (`0x02848910`), `TEMP_UI_TRIGGER` (`0x05B679B0`), and `TEMP_EVT_CTOR` (`0x05CC9FE0`) to capture engine deltas, hashes, condition events, and HUD notification triggers (skipping silent `0x943FC5F5`).
2. Samples lightweight read-only natives at ~4 Hz on the script tick thread (`wanted_level`, `witnesses_active`, `law_aware`, `shooting`, `melee`, `stolen_vehicle`, stealth/takedown kills, and Temperament value/level/condition) to correlate unlabeled hashes into readable reasons.
3. Polls `System32\xinput1_4.dll` (`XInputGetState`) for **D-pad Right** holds and renders smoothly faded text via VISE's DX12 `register_hud` API.

---

## Building from Source

Requires **LLVM-MinGW** (`clang++` on `PATH`, targeting `x86_64-w64-mingw32` UCRT).

```powershell
.\build.ps1
```

This compiles `dist\ClearerCriminalProfile.asi` (statically linked; depends only on `KERNEL32.dll`, `USER32.dll`, and Windows UCRT), verifies PE exports (`vise_plugin_init`, `vise_plugin_shutdown`), and runs the offline test suite (`tests\test_patcher.cpp`) covering `PatchedMemoryFile` ABI/refcounting, config parsing, `ReasonTracker` correlation & fade curves, legacy byte-exact parity, and `DefineShape3` round-trip integrity.

---

## Changelog

### `v0.5.0`
- Fixed `vise_plugin_init` returning `invalid_arg` on VISE 0.9.1 when the host passes a zero-initialized `vise_plugin_info_v1` struct (`info->size` is now treated as an output field and populated by the plugin).
- Simplified default Installation instructions: just drop `ClearerCriminalProfile.asi` into `plugins\`; defaults apply automatically and `settings.json` only needs editing for optional customization.
- Updated release packaging and mod-site listings.

### `v0.4.0`
- Removed `colorblind_okabe_ito` preset (too visually close to HD Ice Blue + badge).
- Removed `colorblind_simulation.png` and `visibility_backgrounds.png` preview sheets.
- Fixed the 1-twip loop-closure seam artifact on `Menu/Badge: Hard` (`c1282`) in the preview renderer.
- Updated hero row lineup banner (`4` icons), side-by-side matrix, and faded reason overlay preview (`reason_overlay_preview.png`).
- Rewrote `README.md` for public release.

### `v0.3.0`
- Upgraded in-memory vector patching to **`DefineShape3` (full RGBA)** with zero curve simplification.
- Replaced the sharp diamond with a **16-arc circular pill badge** (soft drop shadow, glowing accent rim, subtle glass sheen, rounded checkmark) and refined menu badge rim strokes.
- Added dual VODKA + LarpMoreBetter deployment support in `Install-Plugin.ps1`.

### `v0.2.0`
- Added the faded reason overlay on automatic Criminal Profile pop-ups and D-pad Right holds, live 2-second config hot-reload, and `reason_labels` hash overrides.

### `v0.1.0`
- Initial native VISE `.asi` plugin replacing the 481 MB `data.rpf` archive override, with `settings.json` support and icon previews.

---

## License & Credits

- Includes the public VISE C ABI header (`include/vise.h`, MIT license).
- Concept, vector redesign, plugin implementation, and previews by [Observe-1](https://github.com/Observe-1) (LibertyCity profile: [https://libertycity.net/user/Observe/](https://libertycity.net/user/Observe/)).
