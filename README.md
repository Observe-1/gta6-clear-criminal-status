# Clearer Criminal Profile (`gta6-clear-criminal-status`)

![Clearer Criminal Profile v0.3 HD Vector Icons Lineup](previews/hd_icons_lineup.png)

A lightweight, configurable native **VISE `.asi` plugin** for **Grand Theft Auto VI (1.0.2.1 Xbox Series — VODKA & LarpMoreBetter)** that:

1. **HD Professional Icons (v0.3.0):** Upgrades the **Professional** (and optional **Hardened**) Scaleform GFx vector shapes in memory from `DefineShape2` to **`DefineShape3` (full RGBA)** with **zero destructive curve simplification**, a sleek fine rim contour (eliminating lumpy horns on menu badges), a glassy upper-left crest highlight, and a **16-arc silk-smooth circular checkmark pill badge** with a soft drop shadow and subtle upper glass sheen.
2. **Faded Reason Overlay (v0.2.0+):** Every time the Criminal Profile icon appears (automatic shift/event pop-up or holding **D-pad Right**), displays a **small list in faded text** right above the bottom-right icon explaining *why* that icon appeared.

- **Zero RPF replacement** — never modifies `game\data.rpf` and needs no 481 MB `mods\g\data.rpf` copy.
- **Works on both VODKA and LarpMoreBetter (LMB 0.8.1)** — both run VISE `0.9.1` (ABI `1.10`).
- **Fully configurable via `settings.json`** — live hot-reload for overlay settings & custom `reason_labels` every 2 seconds.
- **Preserves vanilla art & animations** — keeps the upward head-nod animation, `DoABC` bytecode, `input_icons.gfx` (TrueKeys), and Violent / Psycho / Irredeemable untouched.

---

## Previews

### v0.3 HD Vector Icons — Side-by-Side Matrix
HUD idle, Menu/Map badge, Pop-Up Emoji Ring, and real 40 px HUD scale (6×–8× supersampled from the live C++ `DefineShape3` output):

![Comparison of all Clearer Criminal Profile v0.3 HD variants](previews/comparison_all_variants.png)

### v0.3 HD Icon + Faded Reason Overlay
Displays faded recent factors right above GTA VI's bottom-right Criminal Profile icon on automatic notifications and D-pad Right holds:

![v0.3 HD icon with faded reason overlay preview](previews/v02_reason_overlay_preview.png)

### Visibility Across Vice City Backgrounds
Contrast over Vice City Sky, Sunny Beach, Neon Night, and Dark Pause UI:

![Visibility across bright and neon backgrounds](previews/visibility_backgrounds.png)

### Colorblind Simulation
Normal, Protanopia, Deuteranopia, Tritanopia, and Grayscale simulation (Machado et al. 2009):

![Colorblind simulation comparison](previews/colorblind_simulation.png)

### Upward Head-Nod Animation Preservation
Frame strip confirming the 16-arc HD badge stays anchored cleanly with zero wobble:

![Upward head-nod animation frames](previews/animation_nod_frames.png)

---

## Icon Presets

| Preset (`settings.json`) | Name | Professional Palette | Hardened Palette | Silhouette & Border |
|---|---|---|---|---|
| `color_only` | **Color-Only (Purist)** | Ice Blue `#38BDF8` / `#0284C7` horns | Vanilla | Fine crisp `0.9 px` rim + subtle crest highlight |
| `color_plus_pip` | **HD Color + Pill Badge (Recommended)** | Ice Blue `#38BDF8` / `#0284C7` horns | Vanilla | 16-arc circular navy badge, glowing `#7DD3FC` rim, soft shadow, glass sheen, white check + `1.45 px` fine rim |
| `colorblind_okabe_ito` | **Colorblind High-Contrast** | Okabe-Ito Sky Blue `#56B4E9` / `#0072B2` | Okabe-Ito Vermilion `#E87A2B` / `#D55E00` | HD circular checkmark badge on Professional + crisp `2.3 px` `#070B14` border on both |
| `emerald_green` | **Emerald Green + Pill Badge** | Emerald `#34D399` / `#059669` horns | Vanilla | HD circular checkmark badge with `#6EE7B7` rim, mint crest highlight + `1.45 px` rim |
| `custom` | **Custom Hex Palette** | Your hex values | Your hex values | Choose `"style": "circle"` (HD) or `"diamond"` (legacy), custom colors & stroke |

---

## Installation (VODKA & LarpMoreBetter)

Requires **VISE ABI 1.6+** (tested against VISE `0.9.1` / ABI `1.10` in both VODKA and LarpMoreBetter `0.8.1`).

### Option 1 — Quick Script (Deploys to Both)
```powershell
.\Install-Plugin.ps1                   # deploys to both VODKA and LARP
.\Install-Plugin.ps1 -Target vodka     # VODKA only
.\Install-Plugin.ps1 -Target larp      # LarpMoreBetter only
```
*(Pass `-ForceOverwriteSettings` when upgrading from an older version to add newly introduced `settings.json` keys like `pip.style`.)*

### Option 2 — Manual Copy
Copy `dist\ClearerCriminalProfile.asi` (and optionally `settings.example.json` renamed to `ClearerCriminalProfile\settings.json`) into:
- **VODKA:** `%LOCALAPPDATA%\VODKA\plugins\`
- **LarpMoreBetter (LMB):** `<LMB>\bin\plugins\` (e.g. `D:\GTA6\GTA6_install\LarpMoreBetter-0.8.1\LarpMoreBetter-0.8.1\bin\plugins\`)

To uninstall, run `.\Install-Plugin.ps1 -Uninstall` or delete `ClearerCriminalProfile.asi`. Safe to install, switch presets, or remove mid-playthrough.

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

### Tips
- **Badge style:** Set `"override_preset": true` and `"style": "diamond"` inside `"pip"` if you prefer the angular v0.1/v0.2 diamond over the v0.3 HD circular pill badge.
- **Presets & custom icons:** Restart the game after changing icon colors/presets (GFx movies are patched when Scaleform loads them).
- **Reason overlay (live hot-reload!):** Edits to `reason_overlay` and `reason_labels` reload automatically within 2 seconds in-game.
- **Custom hash labels:** Set `"debug_log": true` and `"show_raw_hash": true` to log unseen engine `reason_hash` IDs to `vise.log`, then map them cleanly in `"reason_labels"`.

---

## Building from Source

Requires LLVM-MinGW (`clang++` on `PATH`, targeting `x86_64-w64-mingw32` UCRT).

```powershell
.\build.ps1
```

This compiles `dist\ClearerCriminalProfile.asi`, inspects PE exports (`vise_plugin_init`, `vise_plugin_shutdown`) and DLL imports, and runs the offline test suite (`tests\test_patcher.cpp`) covering:
- `PatchedMemoryFile` ABI & refcounting
- JSON parser, custom hex overrides, and v0.2/v0.3 `settings.json` options
- `ReasonTracker` correlation, tier shift header, fade envelope, silent hash skip (`0x943FC5F5`), and manual D-pad Right check
- **12/12 exact byte-for-byte legacy parity** (all 4 presets × 3 GFx movies)
- **12/12 v0.3 HD `DefineShape3` round-trip validation** (header `FileLength` match, full SWF tag walk to `END` tag, and edited shape re-parse verification across all 4 presets × 3 movies)
- Unrelated `blip.gfx` left untouched + dynamic custom purple palette patch

To regenerate the 6×–8× supersampled preview sheets and hero lineup banner:
```powershell
python .\tools\render_v03_previews.py
```

---

## How It Works

### HD In-Memory Vector Patcher (v0.3.0)
1. Hooks Scaleform's SWF/GFx header reader (`RVA 0x01B93640`) via VISE `register_hook` (ABI 1.6), guarded by COFF timestamp `0x6AF783D4` and a 16-byte prologue check.
2. Passes every non-target `.gfx` (including `input_icons.gfx` for TrueKeys) straight through untouched.
3. For `hud.gfx`, `generic_movie.gfx`, and `map_scripted_movie.gfx`, splices rebuilt **`DefineShape3` (`tid=32`, full RGBA)** tags straight into the uncompressed in-memory `GFX*` stream and updates `FileLength` (`header[4..7]`), keeping 100% of Rockstar's original Bézier arcs intact (zero simplification), adding a fine uniform contour rim, and appending the 16-arc silk-smooth circular pill badge.

### Faded Reason Overlay (v0.2.0+)
1. Hooks `TEMP_DELTA_CORE` (`0x02848910`), `TEMP_UI_TRIGGER` (`0x05B679B0`), and `TEMP_EVT_CTOR` (`0x05CC9FE0`) (non-fatal if another plugin already claims one).
2. Samples lightweight read-only natives at ~4 Hz on the script tick thread (`wanted_level`, `witnesses_active`, `law_aware`, `shooting`, `melee`, `stolen_vehicle`, `WAS_PED_KILLED_BY_STEALTH`/`TAKEDOWN`, and Temperament value/level/condition) to correlate unlabeled engine hashes into concise readable factors.
3. Polls `System32\xinput1_4.dll` (`XInputGetState`) for **D-pad Right** hold (bypassing proxy `xinput1_4.dll`) and renders smoothly faded text via VISE's DX12 `register_hud` API.

## Releases

- **`v0.1.0`** — Native VISE `.asi` icon replacer + `settings.json` + preview sheets.
- **`v0.2.0`** — Faded reason-text overlay on automatic icon pop-ups and D-pad Right holds, live hot-reload, and `reason_labels` hash overrides.
- **`v0.3.0`** — HD `DefineShape3` vector overhaul (zero curve simplification, 16-arc circular pill badge with shadow & sheen, fine uniform rims), 6×–8× supersampled README hero lineup banner, and dual deployment to VODKA & LarpMoreBetter.

## License & Credits

- Uses the public VISE C ABI header (`include/vise.h`, MIT license from `VISE`).
- Original vanilla-first UI mod concept by Observe-1.
