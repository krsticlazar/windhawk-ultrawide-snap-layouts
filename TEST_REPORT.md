# Test report: Windows 11 Native Ultrawide Snap Layouts 0.1.0

Date: 2026-12-10. All runtime results below were observed on the machine described here. Anything not observed is listed as unverified.

## Environment

| Item | Value |
|------|-------|
| OS | Windows 11 Pro 26H2, build 26300.10248, x64 |
| Displays | 3440 × 1440 ultrawide at 100 % (no taskbar on it, work area = full screen); primary 2560 × 1600 at 150 % |
| Windhawk | 1.7.3 (winget), `C:\Program Files\Windhawk`, data `C:\ProgramData\Windhawk` |
| Compiler | Windhawk's bundled clang 20, target `x86_64-w64-mingw32` |
| SnapLayout.dll | 2610.28001.0.0, `C:\Windows\SystemApps\MicrosoftWindows.Client.Core_cw5n1h2txyewy\`, PDB GUID `A43A1336-5EA1-4DC0-8D93-95DD0FF718B2`, age 1 |
| twinui.pcshell.dll | 10.0.26100.9278 |
| windowsudk.shellcommon.dll | 10.0.26100.10248 |
| Baseline mod | `windows-11-native-four-column-snap-layout` v1.1. The installed source is identical to upstream commit `81d32ee` (git blob `1fe7cc7a0b9d…`, SHA-256 `7e8887349df5…`). |

Windhawk 1.7.3 has no compile or install CLI. `command-line.txt` documents only `-tray-only`, `-exit`, `-restart` and `-safe-mode`. Installation used the built-in editor: the source was copied into `EditorWorkspace\mod.wh.cpp`, then **Compile Mod** was triggered (by the owner, and later by sending Ctrl+B to the editor window).

## Technical findings

1. **Original mod.** It hooks `SnapModel::Layouts()` (returns `std::vector<SnapLayout>` by value) and finds the native 2 × 2 layout (columns = rows = 2, four 1 × 1 zones covering every cell). It clones that layout with SnapLayout.dll's `vector<SnapLayout>::_Emplace_one_at_back`, then rewrites the four zones into four columns in place. Picker height is adjusted through `get_PickerHeight` and `get_LayoutsAndSuggestions`, plus `IVector<IInspectable>::get_Size`. `SnapBarViewModel::LoadLayouts` limits the Snap Bar path to a single append per load.
2. **Verified layouts**, from disassembling the native constructors:
   - `SnapLayout` (0x50): `+0x00` wstring name, `+0x20` columns, `+0x24` rows, `+0x28` `vector<SnapZone>`, `+0x40..0x48` native ints and grid type.
   - `SnapZone` (0x38): `+0x00` wstring name, `+0x20/+0x24` origin, `+0x28/+0x2C` span, `+0x30` GridUnitType.
3. **Growing past four zones.** SnapLayout.dll exports `SnapZone::SnapZone(wstring const&, Origin const&, Span const&, GridUnitType)`, `SnapZone::~SnapZone` and `vector<SnapZone>::_Assign_counted_range<SnapZone*>`, a standard MSVC assign that uses the native allocator. The mod builds temporary zones with the native constructor, assigns them with the native vector code, then destroys the temporaries with the native destructor. No vector pointer is edited by hand.
4. **No zone-count limit in SnapLayout.dll.** Zone rects come from `GetRectForZone` (work area ÷ columns/rows). Activation (`HandleZoneActivation` → `SnapController::ActivateZone`) passes all zone rects to the shell in a loop, and Snap Bar hit-testing is visual (`FindElementsInHostCoordinates` plus the button `Tag`).
5. **Zone names** are accessibility resource keys and must be unique within a layout. 2 + 1 + 2 uses the native names `TopLeftQuarterZone`, `CenterThirdZone`, `TopRightQuarterZone`, `BottomLeftQuarterZone` and `BottomRightQuarterZone`.
6. **Platform limitation, Windows shell.** `twinui.pcshell.dll` classifies every snapped window into a `SnapRegion` by the work-area edges it touches (`SnapLayoutHelpers::GetSnapRegionAnchorLocations`, `DetermineSnapRegionFromMonitorWorkArea`), and the snapped-window model is built on that. Native layouts only contain zones touching at least two edges. A middle cell of a 3 × 2 or 4 × 2 grid touches only one edge, so the drag/drop arrangement rejects it and the flyout path snaps the window to a different rect.

## Compilation

| Check | Result |
|-------|--------|
| Offline compile with Windhawk's exact flags plus `-Wall -Wextra` | success, 0 warnings |
| Windhawk editor **Compile Mod** | success. Installed as `local@windows-11-native-ultrawide-snap-layouts`, about 80 KB (original: 77,824 bytes) |
| Compile-time layout guard (`LayoutsFit`) | negative test: removing one zone name makes compilation fail, as intended |
| Symbol strings vs local PDB | all 9 match exactly |

## Pre-runtime harness (not in Explorer)

A throwaway test program (kept out of the repository) compiled the unmodified mod source with stubbed Windhawk APIs and loaded the real SnapLayout.dll. It took genuine native layout sets from `LoadDefaultLayouts` for all 16 valid `LayoutType` values (8–23) and ran `AppendCustomLayouts` with mixed settings: 960 iterations, repeated for every code version (final: 4 × 1 and 2 + 1 + 2). Each iteration checked grid structure, unique zone names and duplicate prevention, released everything with the native `vector<SnapLayout>` destructor, and ran `HeapValidate`. **Passed.** Portrait sets have no 2 × 2 layout, so they correctly received no custom layouts.

## Runtime results (Explorer, Snap Bar drag and drop)

Each zone was tested with a disposable WinForms window dragged to the Snap Bar and dropped. "Exact" means the final window frame matched the expected work-area fraction to the pixel.

| Layout | Zone | Result |
|--------|------|--------|
| Native 2 window split | left half | exact |
| Native 25/50/25 | center | exact (442,-1440)-(2162,0) |
| 4 × 1 | columns 1–4 | **all exact**, e.g. column 2 = (442,-1440)-(1302,0) |
| **2 + 1 + 2** | top-left, bottom-left | **exact** (-418,-1440)-(729,-720) and (-418,-720)-(729,0) |
| **2 + 1 + 2** | center (full height) | **exact** (729,-1440)-(1875,0) |
| **2 + 1 + 2** | top-right, bottom-right | **exact** (1875,-1440)-(3022,-720) and (1875,-720)-(3022,0) |
| 3 × 2 (removed) | 4 corners exact; 2 middle cells rejected by win32k | replaced by 2 + 1 + 2 |
| 4 × 2 (removed) | 4 corners exact; 4 middle cells rejected | removed |

Other observations:

- **Snap Bar hover.** A 10-step sweep in one drag moved through all five 2 + 1 + 2 zones and back, then over a native card and 4 × 1 columns. Every step highlighted the right zone, with no freeze. (The removed 3 × 2 froze the bar after its middle cell.)
- **Disable / re-enable.** With the editor's *Enable mod* switch off, Explorer unloaded the module and the Snap Bar showed only the 6 native layouts. With it back on, the module loaded again and exactly one 4 × 1 and one 2 + 1 + 2 card appeared. Repeated loads showed no duplicates.
- **Maximize-button flyout.** It shows the added layouts and the picker height grows correctly (verified with an earlier build). Clicking a zone in the flyout was not verified automatically, because synthetic input opens the flyout unreliably.
- **Stability.** Explorer ran in one process from 13:15 for the whole session, stayed responsive, and logged no crash or hang events. No new resident processes were added; Windhawk keeps its usual two.
- **Resources.** The mod image in Explorer is 108 KB. Code runs only when a picker or the Snap Bar loads layouts.

## Verified / unverified

| Feature | Status |
|---------|--------|
| Native layouts still present and working | verified |
| 4 × 1 in Snap Bar (display, hover, drop, positioning) | verified |
| 2 + 1 + 2 in Snap Bar (display, hover, drop, positioning, all 5 zones) | verified |
| 3 × 2 middle cells | not possible natively (win32k); layout replaced by 2 + 1 + 2 |
| No duplicate layouts | verified (harness and visual) |
| Respects work area and DPI | verified on the 100 % ultrawide; zones are computed by Windows from the work area |
| Maximize-button flyout shows layouts | verified (earlier build) |
| Win+Z | unverified: injected Win+Z is ignored by the shell, and it was not tested manually |
| Zone activation from flyout or Win+Z | unverified |
| Snap Assist | unverified: disabled in the owner's settings (`SnapAssist=0`) and left unchanged at their request |
| Snap Groups on the taskbar | unverified: disabled in the owner's settings (`EnableTaskGroups=0`) |
| Disabling and re-enabling the mod | verified |

## Known limitations

- Windows only snaps to zones touching at least two work-area edges, which rules out uniform 3 × 2 and 4 × 2 grids (see below).
- Both added layouts reuse the native 2 × 2 title ("4 window grid layout") for screen readers. Zone descriptions are correct.
- The mod relies on private symbols, and twinui behaviour can change with Windows updates.

## Root cause of the 3 × 2 middle-cell failure (ETW trace)

A passive ETW session recorded the provider `Microsoft-Windows-Desktop-Shell-Windowing` `{f84aa759-31d3-59bf-2c89-3748cf17fd7e}` (twinui.pcshell.dll) during one Snap Bar drag:

| Hovered zone | Rect the shell returned to the window manager (`OnGetArrangementRects`) | Next callout from win32k |
|---|---|---|
| 4 × 1 column 3 | Action 1, (1302,-1440)-(2162,0) | yes |
| 4 × 1 column 4 | Action 1, (2162,-1440)-(3022,0) | yes |
| 3 × 2 top-left | Action 1, (-418,-1440)-(729,-720) | yes |
| 3 × 2 top-middle | Action 1, **(729,-1440)-(1875,-720), correct** | **none for the rest of the drag; no arrangement on drop** |

SnapLayout.dll, this mod and twinui all hand over the correct rect. The kernel-mode window manager (win32kfull.sys move/size loop) stops calling the shell after receiving a target anchored to only one work-area edge. Separately, the shell's own snap API (used by the flyout) re-derives the rect from its `SnapRegion` model, so it places the window elsewhere.

A user-mode Windhawk mod cannot change either behaviour without positioning windows itself, which this project rules out as simulated snapping. Native middle cells in a 3 × 2 grid are therefore **not achievable**.

**Decision (owner):** remove 3 × 2 and replace it with **2 + 1 + 2**: left and right columns split into top and bottom halves, plus a full-height middle column. Every zone touches two or more edges, and all five snap exactly (see the runtime results).

## Code review (ponytail, ultra)

The final change was reviewed. No bugs or must-fix items were found. Three small items were applied and retested:

1. A compile-time check (`LayoutsFit`) covers every layout: zone count fits the buffers, and layouts that rebuild their zone list have names.
2. The conversion-failure log names the layout setting instead of a misleading grid size.
3. Readme wording.

## Installation status

- `local@windows-11-native-ultrawide-snap-layouts` 0.1.0 is installed and enabled.
- `windows-11-native-four-column-snap-layout` 1.1 is installed and **disabled** (kept as the rollback option).

## Rollback

1. Open Windhawk → *Windows 11 Native Ultrawide Snap Layouts* → turn **Enable mod** off (or delete the mod).
2. Open *Windows 11 Native Four Column Snap Layout* → turn **Enable mod** on.

No Windows settings or system files were changed, so nothing else needs restoring.
