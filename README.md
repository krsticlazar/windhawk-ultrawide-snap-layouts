# Windows 11 Native Ultrawide Snap Layouts

A [Windhawk](https://windhawk.net/) mod that adds extra layouts to the native Windows 11 Snap Layouts, built for ultrawide monitors such as 3440 × 1440. The layouts are real Snap Layouts inside Windows, not an overlay or a separate window manager.

![Snap Bar with the added layouts](docs/snap-bar.png)

## What was already there and what I added

| Layout | Zones | Author |
|--------|-------|--------|
| Six default layouts | — | Microsoft (Windows 11) |
| 4 × 1 | four equal columns | [Hoffelhas](https://github.com/Hoffelhas), from the original *Windows 11 Native Four Column Snap Layout* mod |
| **2 + 1 + 2** | left and right columns split into top and bottom halves, full-height middle column (five zones) | **[krsticlazar](https://github.com/krsticlazar)** |

My work on top of the original mod:

- **The 2 + 1 + 2 layout.** All five zones snap windows to the exact screen area from the Snap Bar.
- **Support for more than four zones.** The original mod could only move the four zones of the native 2 × 2 layout. I rebuild the zone list with Windows' own SnapLayout.dll functions, so the memory stays managed by Windows.
- **Layouts as zone tables.** Each layout is a short list of zones (position, size, name), so several custom layouts live side by side, without duplicates, and each can be turned on or off in the settings.
- **Testing.** Every zone was checked to the pixel on a 3440 × 1440 monitor ([TEST_REPORT.md](TEST_REPORT.md)).

I also tried 3 × 2 and 4 × 2 grids, even with coding agents (Claude Code and Codex), but couldn't get them to work: Windows only snaps windows to zones that touch at least two screen edges, and the middle cells of those grids touch only one. If you manage to build something like that, please get in touch through the social links on [my GitHub profile](https://github.com/krsticlazar).

## Installation

Requires [Windhawk](https://windhawk.net/) 1.7 or later on Windows 11 x64.

1. If it is installed, disable *Windows 11 Native Four Column Snap Layout*. Both mods hook the same functions.
2. In Windhawk, click **Create a new mod**, replace the editor contents with [`mods/windows-11-native-ultrawide-snap-layouts.wh.cpp`](mods/windows-11-native-ultrawide-snap-layouts.wh.cpp) and click **Compile Mod**.
3. Optional: turn individual layouts on or off in the mod's **Settings**.

To roll back, disable or delete the mod in Windhawk and re-enable the original Four Column mod.

## Tested with

- Windows 11 Pro 26H2, build 26300.10248, x64
- SnapLayout.dll 2610.28001.0.0
- Windhawk 1.7.3
- 3440 × 1440 at 100 % scaling, alongside a 2560 × 1600 display at 150 %

The mod relies on undocumented Windows internals. If a Windows update changes them, it leaves the native layouts unchanged.

## Credits and license

Based on [*Windows 11 Native Four Column Snap Layout*](mods/windows-11-native-four-column-snap-layout.wh.cpp) by [Hoffelhas](https://github.com/Hoffelhas), MIT license. Modifications by [Lazar Krstić](https://github.com/krsticlazar), MIT license.

This repository is a fork of [ramensoftware/windhawk-mods](https://github.com/ramensoftware/windhawk-mods), the official Windhawk mod collection. All other mods in `mods/` belong to their respective authors and are unchanged.
