# AGENTS.md

Fork of `ramensoftware/windhawk-mods`. This fork's own work is one Windhawk mod:
`mods/windows-11-native-ultrawide-snap-layouts.wh.cpp`. Everything else is upstream.

## Rules

- Never modify `mods/windows-11-native-four-column-snap-layout.wh.cpp` (upstream baseline, v1.1, commit `81d32ee`) or any other upstream mod.
- One self-contained `.wh.cpp`. No extra executables, services, overlays, timers, polling or third-party dependencies.
- Grow native containers only through SnapLayout.dll's own helpers (`_Emplace_one_at_back`, `SnapZone` ctor/dtor, `vector<SnapZone>::_Assign_counted_range`). Never edit vector pointers by hand.
- Fail safe: if a symbol or structure check fails, leave the native layout collection unchanged.
- Don't force-push, don't open upstream PRs, don't publish to the Windhawk catalog without the owner's approval.

## Workflow

1. Edit the mod in this repo (the canonical source).
2. Compile check with Windhawk's bundled clang (same flags as Windhawk 1.7.3's `compileModInternal`):
   ```sh
   cd "/c/Program Files/Windhawk/Compiler" && ./bin/clang++.exe -std=c++23 -O2 -shared -DUNICODE -D_UNICODE \
     -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -D_WIN32_IE=0x0A00 -DNTDDI_VERSION=0x0A000008 -D__USE_MINGW_ANSI_STDIO=0 -DWH_MOD \
     '-DWH_MOD_ID=L"windows-11-native-ultrawide-snap-layouts"' '-DWH_MOD_VERSION=L"0.1.0"' \
     "C:/Program Files/Windhawk/Engine/1.7.3/64/windhawk.lib" -x c++ - -include windhawk_api.h -target x86_64-w64-mingw32 \
     -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type-mismatch \
     -Wl,--export-all-symbols -o "$TEMP/uw-test.dll" < "<repo>/mods/windows-11-native-ultrawide-snap-layouts.wh.cpp"
   ```
3. Install: Windhawk 1.7.3 has no compile/install CLI. With the mod open in the Windhawk editor, copy the source over `C:\ProgramData\Windhawk\EditorWorkspace\mod.wh.cpp` (the editor reloads it), then click **Compile Mod** (Ctrl+B in the editor).
4. Layouts are zone tables (`kGrids` in the mod). Every zone must touch at least two work-area edges, or Windows won't snap to it.
5. Runtime test in Explorer with disposable windows. Compilation is not proof that it works.

## Verified internals (SnapLayout.dll 2610.28001.0.0)

- `SnapLayout` 0x50: `+0x00` wstring name, `+0x20` columns, `+0x24` rows, `+0x28` `vector<SnapZone>`.
- `SnapZone` 0x38: `+0x00` wstring name, `+0x20` origin column, `+0x24` origin row, `+0x28` column span, `+0x2C` row span, `+0x30` GridUnitType.
- Zone names must be unique within a layout. They are native accessibility resource keys.
- Windows accepts a snap target only if it is anchored to at least two work-area edges. win32k stops the drag arrangement otherwise, and twinui's `SnapRegion` model re-derives such rects. This is not fixable from user mode; see `TEST_REPORT.md`.
