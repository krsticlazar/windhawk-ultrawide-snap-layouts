// ==WindhawkMod==
// @id           windows-11-native-ultrawide-snap-layouts
// @name         Windows 11 Native Ultrawide Snap Layouts
// @description  Adds native 4x1 and 2+1+2 layouts to the Windows 11 Snap Layouts
// @version      0.1.0
// @author       Lazar Krstic
// @github       https://github.com/krsticlazar
// @license      MIT
// @include      explorer.exe
// @architecture x86-64
// ==/WindhawkMod==

// Derived from "Windows 11 Native Four Column Snap Layout" v1.1 by Hoffelhas
// (https://github.com/Hoffelhas), MIT license:
// https://github.com/ramensoftware/windhawk-mods/blob/81d32ee/mods/windows-11-native-four-column-snap-layout.wh.cpp
//
// Original work: native SnapLayout.dll hooks, layout cloning through the
// native vector helper, picker height and Snap Bar handling.
// Modifications by Lazar Krstic: table-driven layout generation, growing the
// native zone vector with SnapLayout.dll's own SnapZone helpers (5 zones),
// multiple custom layouts, duplicate prevention and settings.

// ==WindhawkModReadme==
/*
# Windows 11 Native Ultrawide Snap Layouts

Adds extra grid layouts to the **native** Windows 11 Snap Layouts, aimed at
ultrawide monitors (for example 3440 x 1440):

| Layout    | Zones |
|-----------|-------|
| 4 x 1     | four equal columns |
| 2 + 1 + 2 | left and right columns split into top/bottom halves, full-height middle column (five zones) |

These are real Windows Snap Layouts, not an overlay. They appear in the
**Snap Bar** (drag a window to the top of the screen), the **maximize button
flyout** and **Win+Z**. All original layouts stay available.

Windows only snaps to zones that touch at least two edges of the screen. A
3 x 2 grid can't work natively because its middle cells touch only one edge;
2 + 1 + 2 keeps the split side columns and uses a full-height middle column.

Disable the original *Windows 11 Native Four Column Snap Layout* mod before
enabling this one; both hook the same functions.

## Compatibility

Relies on private `SnapLayout.dll` symbols. If a Windows update changes them,
the mod leaves the native layouts untouched (or Windhawk refuses to load it).

Tested on Windows 11 build 26300.10248 (x86-64), SnapLayout.dll 2610.28001.0.0.
ARM64 is not supported.

## Credits

Based on *Windows 11 Native Four Column Snap Layout* by
[Hoffelhas](https://github.com/Hoffelhas) (MIT).
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- enable4x1: true
  $name: Enable 4 x 1 layout
  $description: Four equal vertical columns
- enable212: true
  $name: Enable 2 + 1 + 2 layout
  $description: >-
    Left and right columns split into top and bottom halves, with a
    full-height middle column (five zones)
*/
// ==/WindhawkModSettings==

#include <windhawk_utils.h>

#include <atomic>

namespace {

// SnapLayout (0x50): +0x00 std::wstring name, +0x20 columns, +0x24 rows,
//                    +0x28 std::vector<SnapZone>, +0x40..0x4C native fields.
// SnapZone   (0x38): +0x00 std::wstring name, +0x20 origin column,
//                    +0x24 origin row, +0x28 column span, +0x2C row span,
//                    +0x30 GridUnitType.
// Verified against SnapLayout.dll 2610.28001.0.0 (constructors disassembled).
constexpr SIZE_T kSnapLayoutSize = 0x50, kSnapZoneSize = 0x38;
enum : SIZE_T { kLayoutColumns = 0x20, kLayoutRows = 0x24, kLayoutZones = 0x28 };
enum : SIZE_T {
    kZoneOriginColumn = 0x20, kZoneOriginRow = 0x24, kZoneColumnSpan = 0x28,
    kZoneRowSpan = 0x2C, kZoneGridUnitType = 0x30,
};

constexpr SIZE_T kMaxReasonableLayoutCount = 32;
constexpr SIZE_T kMaxReasonableZoneCount = 16;

// One additional visible picker row requires 78 logical units (measured by
// the original mod; identical at 100% and 150% scaling).
constexpr int kAdditionalLayoutRowHeight = 78;

struct RawVector {
    void* first;
    void* last;
    void* end;
};

struct ZoneSpec {
    unsigned int column, row, columnSpan, rowSpan;
    const wchar_t* name;  // native zone name; unused for 4-zone layouts
};

struct LayoutSpec {
    unsigned int columns, rows;
    const wchar_t* setting;
    const ZoneSpec* zones;
    unsigned int zoneCount;
};

// Native 2x2, the clone source, in its native zone order.
constexpr ZoneSpec kQuadZones[] = {
    {0, 0, 1, 1}, {1, 0, 1, 1}, {0, 1, 1, 1}, {1, 1, 1, 1}};
constexpr LayoutSpec kQuad = {2, 2, nullptr, kQuadZones, 4};

// 4-zone layouts rewrite the cloned zones in place and keep their names.
constexpr ZoneSpec k4x1Zones[] = {
    {0, 0, 1, 1}, {1, 0, 1, 1}, {2, 0, 1, 1}, {3, 0, 1, 1}};

// Windows only snaps to zones that touch at least two work-area edges (a 3x2
// grid's middle cells are rejected by win32k), hence a full-height middle
// column. Names are existing native zone names, unique within the layout:
// they double as accessibility resource keys.
constexpr ZoneSpec k212Zones[] = {
    {0, 0, 1, 1, L"TopLeftQuarterZone"},
    {1, 0, 1, 2, L"CenterThirdZone"},
    {2, 0, 1, 1, L"TopRightQuarterZone"},
    {0, 1, 1, 1, L"BottomLeftQuarterZone"},
    {2, 1, 1, 1, L"BottomRightQuarterZone"}};

// Appended in this order, after all native layouts.
constexpr LayoutSpec kGrids[] = {
    {4, 1, L"enable4x1", k4x1Zones, ARRAYSIZE(k4x1Zones)},
    {3, 2, L"enable212", k212Zones, ARRAYSIZE(k212Zones)}};
// Every layout must fit the fixed zone buffers, and layouts that rebuild the
// zone list (zone count != 4) need a name for every zone.
constexpr bool LayoutsFit() {
    for (const LayoutSpec& spec : kGrids) {
        if (spec.zoneCount > kMaxReasonableZoneCount) {
            return false;
        }
        for (unsigned int i = 0; i < spec.zoneCount; i++) {
            if (spec.zoneCount != 4 && !spec.zones[i].name) {
                return false;
            }
        }
    }
    return true;
}
static_assert(LayoutsFit());
std::atomic<bool> g_gridEnabled[ARRAYSIZE(kGrids)];

thread_local bool g_inSnapBarLoad = false;
thread_local bool g_snapBarCustomAdded = false;

thread_local SIZE_T g_flyoutLayoutsBefore = 0;
thread_local SIZE_T g_flyoutLayoutsAdded = 0;

// The picker exposes its combined LayoutsAndSuggestions collection as
// IVector<IInspectable>. Since the IVector<IInspectable>::get_Size symbol is
// generic, remember the exact vector pointer returned by this picker and only
// accept size queries for that object.
thread_local void* g_layoutsAndSuggestionsVector = nullptr;
thread_local int g_layoutsAndSuggestionsCount = -1;

std::atomic<bool> g_snapLayoutHookClaimed{false};

// Native SnapLayout.dll functions.
RawVector* (*Layouts_Original)(void* thisPtr, RawVector* returnBuffer);
void* (*EmplaceLayout_Original)(void* vectorThis, const void* sourceLayout);
// SnapZone::SnapZone(std::wstring const&, Origin const&, Span const&,
//                    GridUnitType)
void* (*SnapZoneCtor_Original)(void* thisPtr, const void* name,
                               const unsigned int* origin,
                               const unsigned int* span, int gridUnitType);
void (*SnapZoneDtor_Original)(void* thisPtr);
// std::vector<SnapZone>::_Assign_counted_range<SnapZone*>(SnapZone*, size_t)
void (*ZoneAssign_Original)(void* vectorThis, void* first,
                            unsigned long long count);
HRESULT (*PickerHeight_Original)(void* thisPtr, int* value);
HRESULT (*LayoutsAndSuggestions_Original)(void* thisPtr, void** value);
HRESULT (*InspectableVectorSize_Original)(void* thisPtr, unsigned int* value);
void (*SnapBarLoadLayouts_Original)(void* thisPtr, double scale, int options,
                                    bool flag);
decltype(&LoadLibraryExW) LoadLibraryExW_Original;

// Element count of a native std::vector, or 0 if it looks invalid.
SIZE_T GetVectorCount(const RawVector* vec, SIZE_T elementSize) {
    const auto first = reinterpret_cast<UINT_PTR>(vec->first);
    const auto last = reinterpret_cast<UINT_PTR>(vec->last);
    const auto end = reinterpret_cast<UINT_PTR>(vec->end);
    if (!first || last < first || end < last || (last - first) % elementSize ||
        (end - first) % elementSize) {
        return 0;
    }
    return (last - first) / elementSize;
}

unsigned int& U32(const void* base, SIZE_T offset) {
    return *(unsigned int*)((const BYTE*)base + offset);
}

RawVector* Zones(const void* layout) {
    return (RawVector*)((const BYTE*)layout + kLayoutZones);
}

// True if the layout has exactly the spec's grid size and zones (any order).
bool MatchesSpec(const void* layout, const LayoutSpec& spec) {
    const SIZE_T zoneCount = GetVectorCount(Zones(layout), kSnapZoneSize);
    if (U32(layout, kLayoutColumns) != spec.columns ||
        U32(layout, kLayoutRows) != spec.rows || zoneCount != spec.zoneCount) {
        return false;
    }

    const BYTE* zoneFirst = (const BYTE*)Zones(layout)->first;
    bool used[kMaxReasonableZoneCount] = {};
    for (SIZE_T i = 0; i < zoneCount; i++) {
        const BYTE* zone = zoneFirst + i * kSnapZoneSize;
        bool found = false;
        for (unsigned int j = 0; j < spec.zoneCount && !found; j++) {
            const ZoneSpec& z = spec.zones[j];
            found = !used[j] && U32(zone, kZoneOriginColumn) == z.column &&
                    U32(zone, kZoneOriginRow) == z.row &&
                    U32(zone, kZoneColumnSpan) == z.columnSpan &&
                    U32(zone, kZoneRowSpan) == z.rowSpan;
            used[j] = found;
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

bool CanGrowZones() {
    return SnapZoneCtor_Original && SnapZoneDtor_Original &&
           ZoneAssign_Original;
}

// MSVC x64 std::wstring layout, used only as the read-only name argument of
// the native SnapZone constructor, which copies it with its own allocator.
struct MsvcWString {
    union {
        wchar_t buffer[8];
        const wchar_t* pointer;
    };
    SIZE_T size, capacity;

    explicit MsvcWString(const wchar_t* s) : size(lstrlenW(s)) {
        if (size < 8) {
            for (SIZE_T i = 0; i <= size; i++) {
                buffer[i] = s[i];
            }
            capacity = 7;
        } else {
            pointer = s;
            capacity = size;
        }
    }
};
static_assert(sizeof(MsvcWString) == 0x20);

// Rewrites the zones of a freshly cloned native 2x2 layout into the spec.
bool PatchToLayout(void* layout, const LayoutSpec& spec) {
    if (!MatchesSpec(layout, kQuad)) {
        Wh_Log(L"Cloned layout no longer matches the native 2x2 structure");
        return false;
    }

    BYTE* zoneFirst = (BYTE*)Zones(layout)->first;

    if (spec.zoneCount != 4) {
        // Build the new zones in a temporary buffer with the native SnapZone
        // constructor, then let SnapLayout.dll's own vector code (with its
        // allocator) replace the zone list.
        alignas(8) BYTE temp[kMaxReasonableZoneCount * kSnapZoneSize];
        const int gridUnitType = (int)U32(zoneFirst, kZoneGridUnitType);

        for (unsigned int i = 0; i < spec.zoneCount; i++) {
            const ZoneSpec& z = spec.zones[i];
            const MsvcWString name(z.name);
            const unsigned int origin[2] = {z.column, z.row};
            const unsigned int span[2] = {z.columnSpan, z.rowSpan};
            SnapZoneCtor_Original(temp + i * kSnapZoneSize, &name, origin, span,
                                  gridUnitType);
        }

        // The old zone storage (and zoneFirst) is invalid after this call.
        ZoneAssign_Original(Zones(layout), temp, spec.zoneCount);

        for (unsigned int i = 0; i < spec.zoneCount; i++) {
            SnapZoneDtor_Original(temp + i * kSnapZoneSize);
        }
    } else {
        // Same zone count (4x1): rewrite the cloned zones in place.
        for (unsigned int i = 0; i < 4; i++) {
            BYTE* zone = zoneFirst + i * kSnapZoneSize;
            U32(zone, kZoneOriginColumn) = spec.zones[i].column;
            U32(zone, kZoneOriginRow) = spec.zones[i].row;
            U32(zone, kZoneColumnSpan) = spec.zones[i].columnSpan;
            U32(zone, kZoneRowSpan) = spec.zones[i].rowSpan;
        }
    }

    U32(layout, kLayoutColumns) = spec.columns;
    U32(layout, kLayoutRows) = spec.rows;
    return MatchesSpec(layout, spec);
}

// Appends every enabled custom grid that isn't already in the collection.
// Returns the number of layouts appended.
SIZE_T AppendCustomLayouts(RawVector* vec) {
    if (!EmplaceLayout_Original) {
        return 0;
    }

    SIZE_T added = 0;
    for (SIZE_T g = 0; g < ARRAYSIZE(kGrids); g++) {
        const LayoutSpec& grid = kGrids[g];
        if (!g_gridEnabled[g] || (grid.zoneCount != 4 && !CanGrowZones())) {
            continue;
        }

        // Re-read after every insertion: the vector may have reallocated.
        const SIZE_T count = GetVectorCount(vec, kSnapLayoutSize);
        if (count == 0 || count > kMaxReasonableLayoutCount) {
            Wh_Log(L"Invalid Snap Layout count: %zu", count);
            break;
        }

        const BYTE* vectorFirst = (const BYTE*)vec->first;
        SIZE_T sourceIndex = count;
        bool duplicate = false;
        for (SIZE_T i = 0; i < count && !duplicate; i++) {
            const BYTE* candidate = vectorFirst + i * kSnapLayoutSize;
            duplicate = MatchesSpec(candidate, grid);
            if (sourceIndex == count && MatchesSpec(candidate, kQuad)) {
                sourceIndex = i;
            }
        }
        if (duplicate) {
            continue;
        }
        if (sourceIndex == count) {
            Wh_Log(L"No compatible native 2x2 layout found");
            break;
        }

        // SnapLayout owns a std::wstring and a nested std::vector<SnapZone>.
        // Clone it with SnapLayout.dll's own insertion helper so the deep copy
        // uses the correct allocator. The source pointer is only valid until
        // insertion; the outer vector may reallocate during the call.
        void* newLayout = EmplaceLayout_Original(
            vec, vectorFirst + sourceIndex * kSnapLayoutSize);
        if (!newLayout || newLayout != (BYTE*)vec->last - kSnapLayoutSize) {
            Wh_Log(L"Unexpected appended layout position");
            break;
        }

        // The clone is appended at this point; count it even if patching
        // fails, so picker sizing stays correct.
        added++;

        if (!PatchToLayout(newLayout, grid)) {
            Wh_Log(L"Failed to convert cloned layout (%s)", grid.setting);
            break;
        }
    }
    return added;
}

// -----------------------------------------------------------------------------
// Hooks
// -----------------------------------------------------------------------------

RawVector* Layouts_Hook(void* thisPtr, RawVector* returnBuffer) {
    RawVector* result = Layouts_Original(thisPtr, returnBuffer);
    if (!result) {
        return result;
    }

    if (g_inSnapBarLoad) {
        if (!g_snapBarCustomAdded) {
            g_snapBarCustomAdded = AppendCustomLayouts(result) > 0;
        }
        return result;
    }

    // Don't clear g_layoutsAndSuggestionsVector here. The picker can retrieve
    // that interface before SnapModel::Layouts() is called and keep using the
    // same vector afterward. Reset only the count so stale data from an
    // earlier flyout can't affect the next height calculation.
    g_layoutsAndSuggestionsCount = -1;
    g_flyoutLayoutsBefore = GetVectorCount(result, kSnapLayoutSize);
    g_flyoutLayoutsAdded = AppendCustomLayouts(result);
    return result;
}

HRESULT LayoutsAndSuggestions_Hook(void* thisPtr, void** value) {
    const HRESULT hr = LayoutsAndSuggestions_Original(thisPtr, value);
    if (SUCCEEDED(hr) && value && *value && !g_inSnapBarLoad) {
        g_layoutsAndSuggestionsVector = *value;
    }
    return hr;
}

HRESULT InspectableVectorSize_Hook(void* thisPtr, unsigned int* value) {
    const HRESULT hr = InspectableVectorSize_Original(thisPtr, value);
    if (SUCCEEDED(hr) && value && !g_inSnapBarLoad &&
        thisPtr == g_layoutsAndSuggestionsVector) {
        g_layoutsAndSuggestionsCount = static_cast<int>(*value);
    }
    return hr;
}

HRESULT PickerHeight_Hook(void* thisPtr, int* value) {
    const HRESULT hr = PickerHeight_Original(thisPtr, value);

    // Windows selects the picker arrangement from the native layout count
    // before the custom cards are appended (verified by the original mod):
    // 4 native layouts -> 2 items per row, 6 -> 3. Don't guess for others.
    const SIZE_T perRow = g_flyoutLayoutsBefore == 4   ? 2
                          : g_flyoutLayoutsBefore == 6 ? 3
                                                       : 0;
    const SIZE_T added = g_flyoutLayoutsAdded;
    if (FAILED(hr) || !value || !perRow || added == 0 ||
        g_layoutsAndSuggestionsCount <= 0 ||
        static_cast<SIZE_T>(g_layoutsAndSuggestionsCount) <= added) {
        return hr;
    }

    const SIZE_T after = static_cast<SIZE_T>(g_layoutsAndSuggestionsCount);
    const SIZE_T rowsAfter = (after + perRow - 1) / perRow;
    const SIZE_T rowsBefore = (after - added + perRow - 1) / perRow;
    *value += static_cast<int>(rowsAfter - rowsBefore) *
              kAdditionalLayoutRowHeight;
    return hr;
}

void SnapBarLoadLayouts_Hook(void* thisPtr, double scale, int options,
                             bool flag) {
    // SnapModel::Layouts() serves both the flyout and the Snap Bar, and the
    // Snap Bar can call it more than once per LoadLayouts(). Mark this thread
    // for the call (restored even on exceptions) so the custom layouts are
    // appended once and the flyout logic stays off this path.
    struct Restore {
        bool inLoad = g_inSnapBarLoad, added = g_snapBarCustomAdded;
        ~Restore() {
            g_inSnapBarLoad = inLoad;
            g_snapBarCustomAdded = added;
        }
    } restore;
    g_inSnapBarLoad = true;
    g_snapBarCustomAdded = false;
    SnapBarLoadLayouts_Original(thisPtr, scale, options, flag);
}

// Hooks SnapLayout.dll once, if it is loaded.
bool HookSnapLayoutDll(bool applyHookOperations) {
    HMODULE module = GetModuleHandleW(L"SnapLayout.dll");
    bool expected = false;
    if (!module ||
        !g_snapLayoutHookClaimed.compare_exchange_strong(expected, true)) {
        return module != nullptr;
    }

    WindhawkUtils::SYMBOL_HOOK snapLayoutDllHooks[] = {
        {{LR"(public: class std::vector<struct SnapLayout,class std::allocator<struct SnapLayout> > __cdecl SnapModel::Layouts(void)const )"},
         &Layouts_Original, Layouts_Hook},
        {{LR"(private: struct SnapLayout & __cdecl std::vector<struct SnapLayout,class std::allocator<struct SnapLayout> >::_Emplace_one_at_back<struct SnapLayout const &>(struct SnapLayout const &))"},
         &EmplaceLayout_Original},
        // Needed only for 2+1+2; if any is missing, 2+1+2 is skipped.
        {{LR"(public: __cdecl SnapZone::SnapZone(class std::basic_string<wchar_t,struct std::char_traits<wchar_t>,class std::allocator<wchar_t> > const &,struct Origin const &,struct Span const &,enum winrt::Windows::UI::Xaml::GridUnitType))"},
         &SnapZoneCtor_Original, nullptr, true},
        {{LR"(public: __cdecl SnapZone::~SnapZone(void))"},
         &SnapZoneDtor_Original, nullptr, true},
        {{LR"(private: void __cdecl std::vector<struct SnapZone,class std::allocator<struct SnapZone> >::_Assign_counted_range<struct SnapZone *>(struct SnapZone *,unsigned __int64))"},
         &ZoneAssign_Original, nullptr, true},
        {{LR"(public: virtual int __cdecl winrt::impl::produce<struct winrt::SnapLayout::implementation::SnapLayoutPickerViewModel,struct winrt::SnapLayout::ISnapLayoutPickerViewModel>::get_PickerHeight(int *))"},
         &PickerHeight_Original, PickerHeight_Hook, true},
        {{LR"(public: virtual int __cdecl winrt::impl::produce<struct winrt::SnapLayout::implementation::SnapLayoutPickerViewModel,struct winrt::SnapLayout::ISnapLayoutPickerViewModel>::get_LayoutsAndSuggestions(void * *))"},
         &LayoutsAndSuggestions_Original, LayoutsAndSuggestions_Hook, true},
        {{LR"(public: virtual int __cdecl winrt::impl::produce<struct winrt::impl::inspectable_observable_vector<class std::vector<struct winrt::Windows::Foundation::IInspectable,class std::allocator<struct winrt::Windows::Foundation::IInspectable> >,struct winrt::impl::single_threaded_collection_base>,struct winrt::Windows::Foundation::Collections::IVector<struct winrt::Windows::Foundation::IInspectable> >::get_Size(unsigned int *))"},
         &InspectableVectorSize_Original, InspectableVectorSize_Hook, true},
        {{LR"(public: void __cdecl winrt::SnapLayout::implementation::SnapBarViewModel::LoadLayouts(double,enum winrt::SnapLayout::SnapModelOptions,bool))"},
         &SnapBarLoadLayouts_Original, SnapBarLoadLayouts_Hook},
    };

    if (!WindhawkUtils::HookSymbols(module, snapLayoutDllHooks,
                                    ARRAYSIZE(snapLayoutDllHooks))) {
        Wh_Log(L"Failed to resolve one or more required SnapLayout.dll symbols");
        return false;
    }

    Wh_Log(L"SnapLayout.dll symbols resolved; zone helpers %s",
           CanGrowZones() ? L"available" : L"missing (2+1+2 disabled)");

    if (applyHookOperations && !Wh_ApplyHookOperations()) {
        Wh_Log(L"Failed to apply SnapLayout.dll hook operations");
        return false;
    }
    return true;
}

HMODULE WINAPI LoadLibraryExW_Hook(LPCWSTR lpLibFileName, HANDLE hFile,
                                   DWORD dwFlags) {
    HMODULE module = LoadLibraryExW_Original(lpLibFileName, hFile, dwFlags);
    // Don't depend on the filename passed to LoadLibraryExW; re-check the
    // actual process module list after a successful library load.
    if (module && !g_snapLayoutHookClaimed) {
        HookSnapLayoutDll(true);
    }
    return module;
}

void LoadSettings() {
    for (SIZE_T i = 0; i < ARRAYSIZE(kGrids); i++) {
        g_gridEnabled[i] = Wh_GetIntSetting(kGrids[i].setting) != 0;
    }
}

}  // namespace

BOOL Wh_ModInit() {
#if defined(_M_ARM64) || defined(__aarch64__)
    // Layouts_Hook models the MSVC x64 ABI for a member function returning
    // std::vector by value; native ARM64 passes the indirect result in x8.
    Wh_Log(L"ARM64 is not supported by this mod");
    return FALSE;
#endif

    Wh_Log(L">");
    LoadSettings();

    if (GetModuleHandleW(L"SnapLayout.dll")) {
        return HookSnapLayoutDll(false);
    }

    auto pLoadLibraryExW = reinterpret_cast<decltype(&LoadLibraryExW)>(
        GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "LoadLibraryExW"));
    if (!pLoadLibraryExW ||
        !WindhawkUtils::SetFunctionHook(pLoadLibraryExW, LoadLibraryExW_Hook,
                                        &LoadLibraryExW_Original)) {
        Wh_Log(L"Failed to hook kernelbase!LoadLibraryExW");
        return FALSE;
    }

    Wh_Log(L"SnapLayout.dll isn't loaded yet; waiting for Windows to load it");
    return TRUE;
}

void Wh_ModAfterInit() {
    HookSnapLayoutDll(true);
}

// Applied the next time a picker or the Snap Bar loads its layouts.
void Wh_ModSettingsChanged() {
    LoadSettings();
}
