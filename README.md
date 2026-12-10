# Windows 11 Native Ultrawide Snap Layouts

A [Windhawk](https://windhawk.net/) mod that adds extra grid layouts to the **native** Windows 11 Snap Layouts, aimed at ultrawide monitors such as 3440 × 1440. The new layouts are real Snap Layouts inside the Windows UI, not an overlay or a separate window manager.

![Snap Bar with the added layouts](docs/snap-bar.png)

*The Snap Bar on a 3440 × 1440 monitor: the six native layouts, then the added 4 × 1 and 3 × 2.*

| Layout | Zones | Status |
|--------|-------|--------|
| 4 × 1 | four equal columns | **Stable.** All four columns snap exactly. |
| 3 × 2 | three columns, two rows | **Experimental, off by default.** The four corner zones snap exactly. Windows rejects the two middle cells (see [Known limitations](#known-limitations)). |

All original Windows layouts stay available.

## How it works

The mod runs inside `explorer.exe` and hooks private functions of `SnapLayout.dll`, the component behind the Snap Bar, the maximize-button flyout and Win+Z:

- `SnapModel::Layouts()` returns the native layout list. The mod clones the native 2 × 2 layout with SnapLayout.dll's own `vector::_Emplace_one_at_back` (allocator-aware deep copy) and turns the clone into a columns × rows grid.
- For grids with more than four zones, the zone list is rebuilt with the native `SnapZone` constructor and `vector<SnapZone>::_Assign_counted_range`, so all memory stays owned by SnapLayout.dll's allocator.
- Picker height and Snap Bar loading are adjusted so the extra cards fit.
- If a symbol or structure check fails, the native layouts are left untouched.

It is lightweight: no extra processes, threads, timers or polling. Work happens only when a picker or the Snap Bar loads its layouts. The compiled mod is about 80 KB.

## Installation

Requires [Windhawk](https://windhawk.net/) 1.7 or later on Windows 11 x64.

1. If it is installed, disable *Windows 11 Native Four Column Snap Layout*. Both mods hook the same functions.
2. In Windhawk, click **Create a new mod**, replace the editor contents with [`mods/windows-11-native-ultrawide-snap-layouts.wh.cpp`](mods/windows-11-native-ultrawide-snap-layouts.wh.cpp) and click **Compile Mod**.
3. Optional: in the mod's **Settings**, turn the 3 × 2 layout on or off.

To roll back, disable or delete the mod in Windhawk and re-enable the original Four Column mod.

## Tested with

- Windows 11 Pro 26H2, build 26300.10248, x64
- SnapLayout.dll 2610.28001.0.0, twinui.pcshell.dll 10.0.26100.9278
- Windhawk 1.7.3
- 3440 × 1440 at 100 % scaling, alongside a 2560 × 1600 display at 150 %

Details are in [TEST_REPORT.md](TEST_REPORT.md).

## Known limitations

- **3 × 2 middle cells.** Windows only snaps to targets anchored to at least two work-area edges. Every native layout satisfies this; the top-middle and bottom-middle cells of a 3 × 2 grid touch only one edge. An ETW trace shows the mod and the shell pass the correct rect, but the kernel window manager (win32k) stops the drag arrangement for it, so a drop there doesn't snap. The shell's snap API (used by the flyout) also re-derives the position from its edge-based `SnapRegion` model. A user-mode mod can't change this without positioning windows itself, so 3 × 2 stays experimental (corners only) and off by default.
- The mod uses undocumented internals. A Windows update can change them, in which case the mod leaves the native layouts unchanged or Windhawk can't load it.
- ARM64 is not supported.

## Credits and license

Based on [*Windows 11 Native Four Column Snap Layout*](mods/windows-11-native-four-column-snap-layout.wh.cpp) by [Hoffelhas](https://github.com/Hoffelhas), MIT license. Modifications by [Lazar Krstić](https://github.com/krsticlazar), MIT license.

This repository is a fork of [ramensoftware/windhawk-mods](https://github.com/ramensoftware/windhawk-mods), the official Windhawk mod collection. All other mods in `mods/` belong to their respective authors and are unchanged.
