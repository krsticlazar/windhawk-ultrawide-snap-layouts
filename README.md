# Windows 11 Native Ultrawide Snap Layouts

A [Windhawk](https://windhawk.net/) mod that adds extra layouts to the **native** Windows 11 Snap Layouts, aimed at ultrawide monitors such as 3440 × 1440. The new layouts are real Snap Layouts inside the Windows UI, not an overlay or a separate window manager.

![Snap Bar with the added layouts](docs/snap-bar.png)

*The Snap Bar on a 3440 × 1440 monitor: the six native layouts, then the added 4 × 1 and 2 + 1 + 2.*

| Layout | Zones |
|--------|-------|
| 4 × 1 | four equal columns |
| 2 + 1 + 2 | left and right columns split into top and bottom halves, with a full-height middle column (five zones) |

In the Snap Bar (drag a window to the top of the screen), every zone of both layouts snaps the window to the exact work-area rectangle. The layouts also appear in the maximize-button flyout. All original Windows layouts stay available, and each added layout can be turned off in the mod settings.

## How it works

The mod runs inside `explorer.exe` and hooks private functions of `SnapLayout.dll`, the component behind the Snap Bar, the maximize-button flyout and Win+Z:

- `SnapModel::Layouts()` returns the native layout list. The mod clones the native 2 × 2 layout with SnapLayout.dll's own `vector::_Emplace_one_at_back` (an allocator-aware deep copy). It then rewrites the clone from a small zone table: grid size, plus position, span and native zone name of each zone.
- To get more than four zones, the zone list is rebuilt with the native `SnapZone` constructor and `vector<SnapZone>::_Assign_counted_range`. All memory stays owned by SnapLayout.dll's allocator.
- Picker height and Snap Bar loading are adjusted so the extra cards fit. Layouts that are already present are never added twice.
- If a symbol or structure check fails, the native layouts are left untouched.

It is lightweight: no extra processes, threads, timers or polling. Work happens only when a picker or the Snap Bar loads its layouts. The compiled mod is about 80 KB.

## Why there is no 3 × 2

Windows only snaps a window to a zone that touches at least two edges of the work area. Every native layout follows this rule. The middle cells of a 3 × 2 grid touch only one edge. An ETW trace showed that the mod and the shell hand Windows the correct rectangle, but the kernel window manager (win32k) stops the drag arrangement for it. A user-mode mod can't change that without moving windows itself, which this project rules out. 2 + 1 + 2 keeps the split side columns and makes the middle column full height, so every zone is valid. Details are in [TEST_REPORT.md](TEST_REPORT.md).

## Installation

Requires [Windhawk](https://windhawk.net/) 1.7 or later on Windows 11 x64.

1. If it is installed, disable *Windows 11 Native Four Column Snap Layout*. Both mods hook the same functions.
2. In Windhawk, click **Create a new mod**, replace the editor contents with [`mods/windows-11-native-ultrawide-snap-layouts.wh.cpp`](mods/windows-11-native-ultrawide-snap-layouts.wh.cpp) and click **Compile Mod**.
3. Optional: turn individual layouts on or off in the mod's **Settings**.

To roll back, disable or delete the mod in Windhawk and re-enable the original Four Column mod.

## Tested with

- Windows 11 Pro 26H2, build 26300.10248, x64
- SnapLayout.dll 2610.28001.0.0, twinui.pcshell.dll 10.0.26100.9278
- Windhawk 1.7.3
- 3440 × 1440 at 100 % scaling, alongside a 2560 × 1600 display at 150 %

## Known limitations

- The mod uses undocumented internals. A Windows update can change them, in which case the mod leaves the native layouts unchanged or Windhawk can't load it.
- Both added layouts reuse the native 2 × 2 layout's title, so screen readers announce their cards as "4 window grid layout". Each zone has a correct description, for example "Center third, 33% width, 100% height".
- ARM64 is not supported.

## Credits and license

Based on [*Windows 11 Native Four Column Snap Layout*](mods/windows-11-native-four-column-snap-layout.wh.cpp) by [Hoffelhas](https://github.com/Hoffelhas), MIT license. Modifications by [Lazar Krstić](https://github.com/krsticlazar), MIT license.

This repository is a fork of [ramensoftware/windhawk-mods](https://github.com/ramensoftware/windhawk-mods), the official Windhawk mod collection. All other mods in `mods/` belong to their respective authors and are unchanged.
