// ==WindhawkMod==
// @id           windows-11-native-ultrawide-snap-layouts
// @name         Windows 11 Native Ultrawide Snap Layouts
// @description  Adds native 4x1, 3x2 and 4x2 grid layouts to the Windows 11 Snap Layouts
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
// Modifications by Lazar Krstic: generic columns x rows grid generation,
// growing the native zone vector with SnapLayout.dll's own SnapZone helpers
// (6 and 8 zones), multiple custom layouts, duplicate prevention and settings.

// ==WindhawkModReadme==
/*
# Windows 11 Native Ultrawide Snap Layouts

Adds extra grid layouts to the **native** Windows 11 Snap Layouts, aimed at
ultrawide monitors (for example 3440 x 1440):

| Layout | Zones |
|--------|-------|
| 4 x 1  | four equal columns |
| 3 x 2  | three columns, two rows (six zones) |
| 4 x 2  | four columns, two rows (eight zones) |

The layouts are real Windows Snap Layouts, not an overlay. They appear in the
**Snap Bar** (drag a window to the top of the screen), the **maximize button
flyout**, **Win+Z**, and work with **Snap Assist** and **Snap Groups**. All
original Windows layouts stay available. Each layout can be turned off in the
mod settings.

Disable the original *Windows 11 Native Four Column Snap Layout* mod before
enabling this one; both hook the same functions.

## Compatibility

Relies on private `SnapLayout.dll` symbols. If a Windows update changes them,
the mod leaves the native layouts untouched (or Windhawk refuses to load it).

Tested on Windows 11 build 26300.7309 (x86-64), SnapLayout.dll 2610.28001.0.0.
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
- enable3x2: true
  $name: Enable 3 x 2 layout
  $description: Three columns and two rows (six zones)
- enable4x2: true
  $name: Enable 4 x 2 layout
  $description: Four columns and two rows (eight zones)
*/
// ==/WindhawkModSettings==

#include <windhawk_utils.h>

#include <windows.h>

#include <atomic>
#include <cstring>

namespace {

constexpr SIZE_T kSnapLayoutSize = 0x50;
constexpr SIZE_T kSnapZoneSize = 0x38;

constexpr SIZE_T kMaxReasonableLayoutCount = 32;
constexpr SIZE_T kMaxReasonableZoneCount = 16;

// Largest custom grid (4x2).
constexpr unsigned int kMaxCustomZones = 8;

// One additional visible picker row requires 78 logical units (measured by
// the original mod; identical at 100% and 150% scaling).
constexpr int kAdditionalLayoutRowHeight = 78;

struct RawVector {
    void* first;
    void* last;
    void* end;
};

struct GridSpec {
    unsigned int columns;
    unsigned int rows;
};

// Appended in this order, after all native layouts.
constexpr GridSpec kGrids[] = {{4, 1}, {3, 2}, {4, 2}};
constexpr const wchar_t* kGridSettings[] = {L"enable4x1", L"enable3x2",
                                            L"enable4x2"};
std::atomic<bool> g_gridEnabled[ARRAYSIZE(kGrids)];

thread_local bool g_inSnapBarLoad = false;
thread_local bool g_snapBarCustomAdded = false;

thread_local SIZE_T g_flyoutLayoutsBefore = 0;
thread_local SIZE_T g_flyoutLayoutsAfter = 0;

// The picker exposes its combined LayoutsAndSuggestions collection as
// IVector<IInspectable>. Since the IVector<IInspectable>::get_Size symbol is
// generic, remember the exact vector pointer returned by this picker and only
// accept size queries for that object.
thread_local void* g_layoutsAndSuggestionsVector = nullptr;
thread_local int g_layoutsAndSuggestionsCount = -1;

std::atomic<bool> g_snapLayoutHookClaimed{false};

// -----------------------------------------------------------------------------
// Native SnapLayout.dll functions
// -----------------------------------------------------------------------------

using Layouts_t = RawVector*(__cdecl*)(void* thisPtr, RawVector* returnBuffer);
Layouts_t Layouts_Original = nullptr;

using EmplaceLayout_t = void*(__cdecl*)(void* vectorThis,
                                        const void* sourceLayout);
EmplaceLayout_t EmplaceLayout_Original = nullptr;

// SnapZone::SnapZone(std::wstring const& name, Origin const&, Span const&,
//                    GridUnitType)
using SnapZoneCtor_t = void*(__cdecl*)(void* thisPtr,
                                       const void* name,
                                       const unsigned int* origin,
                                       const unsigned int* span,
                                       int gridUnitType);
SnapZoneCtor_t SnapZoneCtor_Original = nullptr;

using SnapZoneDtor_t = void(__cdecl*)(void* thisPtr);
SnapZoneDtor_t SnapZoneDtor_Original = nullptr;

// std::vector<SnapZone>::_Assign_counted_range<SnapZone*>(SnapZone*, size_t)
using ZoneAssign_t = void(__cdecl*)(void* vectorThis,
                                    void* first,
                                    unsigned long long count);
ZoneAssign_t ZoneAssign_Original = nullptr;

using PickerHeight_t = HRESULT(__cdecl*)(void* thisPtr, int* value);
PickerHeight_t PickerHeight_Original = nullptr;

using LayoutsAndSuggestions_t = HRESULT(__cdecl*)(void* thisPtr, void** value);
LayoutsAndSuggestions_t LayoutsAndSuggestions_Original = nullptr;

using InspectableVectorSize_t = HRESULT(__cdecl*)(void* thisPtr,
                                                  unsigned int* value);
InspectableVectorSize_t InspectableVectorSize_Original = nullptr;

using SnapBarLoadLayouts_t = void(__cdecl*)(void* thisPtr,
                                            double scale,
                                            int options,
                                            bool flag);
SnapBarLoadLayouts_t SnapBarLoadLayouts_Original = nullptr;

using LoadLibraryExW_t = decltype(&LoadLibraryExW);
LoadLibraryExW_t LoadLibraryExW_Original = nullptr;

// -----------------------------------------------------------------------------
// Snap Bar state
// -----------------------------------------------------------------------------

// SnapModel::Layouts() is used by both the flyout and Snap Bar. The Snap Bar
// can call it more than once during one LoadLayouts() operation, so keep
// thread-local state for the duration of that call to append the custom
// layouts only once and to keep flyout-specific logic off the Snap Bar path.
class ScopedSnapBarState {
  public:
    ScopedSnapBarState()
        : previousInSnapBarLoad_(g_inSnapBarLoad),
          previousCustomAdded_(g_snapBarCustomAdded) {
        g_inSnapBarLoad = true;
        g_snapBarCustomAdded = false;
    }

    ~ScopedSnapBarState() {
        g_inSnapBarLoad = previousInSnapBarLoad_;
        g_snapBarCustomAdded = previousCustomAdded_;
    }

    ScopedSnapBarState(const ScopedSnapBarState&) = delete;
    ScopedSnapBarState& operator=(const ScopedSnapBarState&) = delete;

  private:
    bool previousInSnapBarLoad_;
    bool previousCustomAdded_;
};

// -----------------------------------------------------------------------------
// Raw object helpers
//
// SnapLayout (0x50):  +0x00 std::wstring name, +0x20 columns, +0x24 rows,
//                     +0x28 std::vector<SnapZone>, +0x40..0x4C native fields.
// SnapZone   (0x38):  +0x00 std::wstring name, +0x20 origin column,
//                     +0x24 origin row, +0x28 column span, +0x2C row span,
//                     +0x30 GridUnitType.
// Verified against SnapLayout.dll 2610.28001.0.0 (constructors disassembled).
// -----------------------------------------------------------------------------

constexpr SIZE_T kLayoutColumns = 0x20;
constexpr SIZE_T kLayoutRows = 0x24;
constexpr SIZE_T kLayoutZones = 0x28;
constexpr SIZE_T kZoneOriginColumn = 0x20;
constexpr SIZE_T kZoneOriginRow = 0x24;
constexpr SIZE_T kZoneColumnSpan = 0x28;
constexpr SIZE_T kZoneRowSpan = 0x2C;
constexpr SIZE_T kZoneGridUnitType = 0x30;

SIZE_T GetVectorCount(const RawVector* vec, SIZE_T elementSize) {
    if (!vec || !vec->first || !vec->last || !vec->end) {
        return 0;
    }

    const auto* first = reinterpret_cast<const BYTE*>(vec->first);
    const auto* last = reinterpret_cast<const BYTE*>(vec->last);
    const auto* end = reinterpret_cast<const BYTE*>(vec->end);

    if (last < first || end < last) {
        return 0;
    }

    const SIZE_T sizeBytes = static_cast<SIZE_T>(last - first);
    const SIZE_T capacityBytes = static_cast<SIZE_T>(end - first);

    if (sizeBytes % elementSize != 0 || capacityBytes % elementSize != 0) {
        return 0;
    }

    return sizeBytes / elementSize;
}

unsigned int ReadU32(const void* base, SIZE_T offset) {
    unsigned int value = 0;
    memcpy(&value, reinterpret_cast<const BYTE*>(base) + offset,
           sizeof(value));
    return value;
}

void WriteU32(void* base, SIZE_T offset, unsigned int value) {
    memcpy(reinterpret_cast<BYTE*>(base) + offset, &value, sizeof(value));
}

RawVector* LayoutZoneVector(void* layout) {
    return reinterpret_cast<RawVector*>(reinterpret_cast<BYTE*>(layout) +
                                        kLayoutZones);
}

bool GetZoneVector(const void* layout, BYTE** firstOut, SIZE_T* countOut) {
    if (!layout || !firstOut || !countOut) {
        return false;
    }

    RawVector zones{};
    memcpy(&zones, reinterpret_cast<const BYTE*>(layout) + kLayoutZones,
           sizeof(zones));

    const SIZE_T count = GetVectorCount(&zones, kSnapZoneSize);
    if (count == 0 || count > kMaxReasonableZoneCount) {
        return false;
    }

    *firstOut = reinterpret_cast<BYTE*>(zones.first);
    *countOut = count;
    return true;
}

// True if the layout is a columns x rows grid of 1x1 zones, each cell used
// exactly once.
bool IsUniformGrid(const void* layout,
                   unsigned int columns,
                   unsigned int rows) {
    if (!layout || ReadU32(layout, kLayoutColumns) != columns ||
        ReadU32(layout, kLayoutRows) != rows ||
        columns * rows > kMaxReasonableZoneCount) {
        return false;
    }

    BYTE* zoneFirst = nullptr;
    SIZE_T zoneCount = 0;
    if (!GetZoneVector(layout, &zoneFirst, &zoneCount) ||
        zoneCount != columns * rows) {
        return false;
    }

    bool found[kMaxReasonableZoneCount] = {};
    for (SIZE_T i = 0; i < zoneCount; i++) {
        const BYTE* zone = zoneFirst + i * kSnapZoneSize;
        const unsigned int column = ReadU32(zone, kZoneOriginColumn);
        const unsigned int row = ReadU32(zone, kZoneOriginRow);

        if (column >= columns || row >= rows ||
            ReadU32(zone, kZoneColumnSpan) != 1 ||
            ReadU32(zone, kZoneRowSpan) != 1 ||
            found[row * columns + column]) {
            return false;
        }

        found[row * columns + column] = true;
    }

    return true;
}

// -----------------------------------------------------------------------------
// Native grid creation
// -----------------------------------------------------------------------------

bool CanGrowZones() {
    return SnapZoneCtor_Original && SnapZoneDtor_Original &&
           ZoneAssign_Original;
}

// Rewrites the zones of a freshly cloned native 2x2 layout into a
// columns x rows grid (row-major order).
bool PatchToGrid(void* layout, const GridSpec& grid) {
    if (!IsUniformGrid(layout, 2, 2)) {
        Wh_Log(L"Cloned layout no longer matches the native 2x2 structure");
        return false;
    }

    BYTE* zoneFirst = nullptr;
    SIZE_T zoneCount = 0;
    GetZoneVector(layout, &zoneFirst, &zoneCount);

    const unsigned int newCount = grid.columns * grid.rows;

    if (newCount != zoneCount) {
        // Build the new zones in a temporary buffer with the native SnapZone
        // constructor, then let SnapLayout.dll's own vector code (with its
        // allocator) replace the zone list. Each zone keeps the native name of
        // the quadrant it overlaps, used for accessibility and telemetry.
        alignas(8) BYTE temp[kMaxCustomZones * kSnapZoneSize];

        for (unsigned int i = 0; i < newCount; i++) {
            const unsigned int column = i % grid.columns;
            const unsigned int row = i / grid.columns;
            const unsigned int quadColumn = column * 2 / grid.columns;
            const unsigned int quadRow = row * 2 / grid.rows;

            const BYTE* nameSource = zoneFirst;
            for (SIZE_T z = 0; z < zoneCount; z++) {
                const BYTE* zone = zoneFirst + z * kSnapZoneSize;
                if (ReadU32(zone, kZoneOriginColumn) == quadColumn &&
                    ReadU32(zone, kZoneOriginRow) == quadRow) {
                    nameSource = zone;
                    break;
                }
            }

            const unsigned int origin[2] = {column, row};
            const unsigned int span[2] = {1, 1};
            SnapZoneCtor_Original(
                temp + i * kSnapZoneSize, nameSource, origin, span,
                static_cast<int>(ReadU32(nameSource, kZoneGridUnitType)));
        }

        // The old zone storage (and zoneFirst) is invalid after this call.
        ZoneAssign_Original(LayoutZoneVector(layout), temp, newCount);

        for (unsigned int i = 0; i < newCount; i++) {
            SnapZoneDtor_Original(temp + i * kSnapZoneSize);
        }

        if (!GetZoneVector(layout, &zoneFirst, &zoneCount) ||
            zoneCount != newCount) {
            Wh_Log(L"Unexpected zone vector after native assignment");
            return false;
        }
    } else {
        // Same zone count (4x1): rewrite the cloned zones in place.
        for (unsigned int i = 0; i < newCount; i++) {
            BYTE* zone = zoneFirst + i * kSnapZoneSize;
            WriteU32(zone, kZoneOriginColumn, i % grid.columns);
            WriteU32(zone, kZoneOriginRow, i / grid.columns);
            WriteU32(zone, kZoneColumnSpan, 1);
            WriteU32(zone, kZoneRowSpan, 1);
        }
    }

    WriteU32(layout, kLayoutColumns, grid.columns);
    WriteU32(layout, kLayoutRows, grid.rows);

    return IsUniformGrid(layout, grid.columns, grid.rows);
}

// Appends every enabled custom grid that isn't already in the collection.
// Returns the number of layouts appended.
SIZE_T AppendCustomLayouts(RawVector* vec) {
    if (!vec || !EmplaceLayout_Original) {
        return 0;
    }

    SIZE_T added = 0;

    for (SIZE_T g = 0; g < ARRAYSIZE(kGrids); g++) {
        const GridSpec& grid = kGrids[g];

        if (!g_gridEnabled[g].load(std::memory_order_relaxed) ||
            (grid.columns * grid.rows != 4 && !CanGrowZones())) {
            continue;
        }

        // Re-read after every insertion: the vector may have reallocated.
        const SIZE_T count = GetVectorCount(vec, kSnapLayoutSize);
        if (count == 0 || count > kMaxReasonableLayoutCount) {
            Wh_Log(L"Invalid Snap Layout count: %zu", count);
            break;
        }

        const BYTE* vectorFirst = reinterpret_cast<const BYTE*>(vec->first);
        SIZE_T sourceIndex = count;
        bool duplicate = false;

        for (SIZE_T i = 0; i < count; i++) {
            const BYTE* candidate = vectorFirst + i * kSnapLayoutSize;
            if (IsUniformGrid(candidate, grid.columns, grid.rows)) {
                duplicate = true;
                break;
            }
            if (sourceIndex == count && IsUniformGrid(candidate, 2, 2)) {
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

        if (!newLayout ||
            newLayout != reinterpret_cast<BYTE*>(vec->last) - kSnapLayoutSize) {
            Wh_Log(L"Unexpected appended layout position");
            break;
        }

        // The clone is appended at this point; count it even if patching
        // fails, so picker sizing stays correct.
        added++;

        if (!PatchToGrid(newLayout, grid)) {
            Wh_Log(L"Failed to convert cloned layout to %ux%u", grid.columns,
                   grid.rows);
            break;
        }
    }

    return added;
}

// -----------------------------------------------------------------------------
// Hooks
// -----------------------------------------------------------------------------

RawVector* __cdecl Layouts_Hook(void* thisPtr, RawVector* returnBuffer) {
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
    g_flyoutLayoutsAfter = g_flyoutLayoutsBefore + AppendCustomLayouts(result);

    return result;
}

HRESULT __cdecl LayoutsAndSuggestions_Hook(void* thisPtr, void** value) {
    const HRESULT hr = LayoutsAndSuggestions_Original(thisPtr, value);

    if (SUCCEEDED(hr) && value && *value && !g_inSnapBarLoad) {
        g_layoutsAndSuggestionsVector = *value;
    }

    return hr;
}

HRESULT __cdecl InspectableVectorSize_Hook(void* thisPtr,
                                           unsigned int* value) {
    const HRESULT hr = InspectableVectorSize_Original(thisPtr, value);

    if (SUCCEEDED(hr) && value && !g_inSnapBarLoad &&
        thisPtr == g_layoutsAndSuggestionsVector) {
        g_layoutsAndSuggestionsCount = static_cast<int>(*value);
    }

    return hr;
}

HRESULT __cdecl PickerHeight_Hook(void* thisPtr, int* value) {
    const HRESULT hr = PickerHeight_Original(thisPtr, value);

    const SIZE_T added = g_flyoutLayoutsAfter - g_flyoutLayoutsBefore;

    if (FAILED(hr) || !value || added == 0 || g_flyoutLayoutsBefore == 0 ||
        g_layoutsAndSuggestionsCount <= 0 ||
        static_cast<SIZE_T>(g_layoutsAndSuggestionsCount) <= added) {
        return hr;
    }

    // Windows selects the picker arrangement from the native layout count
    // before the custom cards are appended (verified by the original mod):
    //   4 native layouts -> 2 items per row
    //   6 native layouts -> 3 items per row
    SIZE_T itemsPerRow = 0;
    if (g_flyoutLayoutsBefore == 4) {
        itemsPerRow = 2;
    } else if (g_flyoutLayoutsBefore == 6) {
        itemsPerRow = 3;
    } else {
        // Unknown native arrangement. Don't guess.
        return hr;
    }

    const SIZE_T combinedAfter =
        static_cast<SIZE_T>(g_layoutsAndSuggestionsCount);
    const SIZE_T combinedBefore = combinedAfter - added;

    const SIZE_T rowsBefore = (combinedBefore + itemsPerRow - 1) / itemsPerRow;
    const SIZE_T rowsAfter = (combinedAfter + itemsPerRow - 1) / itemsPerRow;

    *value += static_cast<int>(rowsAfter - rowsBefore) *
              kAdditionalLayoutRowHeight;

    return hr;
}

void __cdecl SnapBarLoadLayouts_Hook(void* thisPtr,
                                     double scale,
                                     int options,
                                     bool flag) {
    ScopedSnapBarState scopedState;
    SnapBarLoadLayouts_Original(thisPtr, scale, options, flag);
}

// -----------------------------------------------------------------------------
// Symbol hooks
// -----------------------------------------------------------------------------

bool HookSnapLayoutDll(HMODULE module, bool applyHookOperations) {
    if (!module) {
        return false;
    }

    bool expected = false;
    if (!g_snapLayoutHookClaimed.compare_exchange_strong(expected, true)) {
        return true;
    }

    WindhawkUtils::SYMBOL_HOOK snapLayoutDllHooks[] = {
        {
            {LR"(public: class std::vector<struct SnapLayout,class std::allocator<struct SnapLayout> > __cdecl SnapModel::Layouts(void)const )"},
            &Layouts_Original,
            Layouts_Hook,
        },
        {
            {LR"(private: struct SnapLayout & __cdecl std::vector<struct SnapLayout,class std::allocator<struct SnapLayout> >::_Emplace_one_at_back<struct SnapLayout const &>(struct SnapLayout const &))"},
            &EmplaceLayout_Original,
            nullptr,
        },
        // Needed only for grids with a zone count other than four. If any is
        // missing, the 3x2 and 4x2 layouts are skipped.
        {
            {LR"(public: __cdecl SnapZone::SnapZone(class std::basic_string<wchar_t,struct std::char_traits<wchar_t>,class std::allocator<wchar_t> > const &,struct Origin const &,struct Span const &,enum winrt::Windows::UI::Xaml::GridUnitType))"},
            &SnapZoneCtor_Original,
            nullptr,
            true,
        },
        {
            {LR"(public: __cdecl SnapZone::~SnapZone(void))"},
            &SnapZoneDtor_Original,
            nullptr,
            true,
        },
        {
            {LR"(private: void __cdecl std::vector<struct SnapZone,class std::allocator<struct SnapZone> >::_Assign_counted_range<struct SnapZone *>(struct SnapZone *,unsigned __int64))"},
            &ZoneAssign_Original,
            nullptr,
            true,
        },
        {
            {LR"(public: virtual int __cdecl winrt::impl::produce<struct winrt::SnapLayout::implementation::SnapLayoutPickerViewModel,struct winrt::SnapLayout::ISnapLayoutPickerViewModel>::get_PickerHeight(int *))"},
            &PickerHeight_Original,
            PickerHeight_Hook,
            true,
        },
        {
            {LR"(public: virtual int __cdecl winrt::impl::produce<struct winrt::SnapLayout::implementation::SnapLayoutPickerViewModel,struct winrt::SnapLayout::ISnapLayoutPickerViewModel>::get_LayoutsAndSuggestions(void * *))"},
            &LayoutsAndSuggestions_Original,
            LayoutsAndSuggestions_Hook,
            true,
        },
        {
            {LR"(public: virtual int __cdecl winrt::impl::produce<struct winrt::impl::inspectable_observable_vector<class std::vector<struct winrt::Windows::Foundation::IInspectable,class std::allocator<struct winrt::Windows::Foundation::IInspectable> >,struct winrt::impl::single_threaded_collection_base>,struct winrt::Windows::Foundation::Collections::IVector<struct winrt::Windows::Foundation::IInspectable> >::get_Size(unsigned int *))"},
            &InspectableVectorSize_Original,
            InspectableVectorSize_Hook,
            true,
        },
        {
            {LR"(public: void __cdecl winrt::SnapLayout::implementation::SnapBarViewModel::LoadLayouts(double,enum winrt::SnapLayout::SnapModelOptions,bool))"},
            &SnapBarLoadLayouts_Original,
            SnapBarLoadLayouts_Hook,
        },
    };

    if (!WindhawkUtils::HookSymbols(module, snapLayoutDllHooks,
                                    ARRAYSIZE(snapLayoutDllHooks))) {
        Wh_Log(L"Failed to resolve one or more required SnapLayout.dll symbols");
        return false;
    }

    Wh_Log(L"SnapLayout.dll symbols resolved; zone helpers %s",
           CanGrowZones() ? L"available" : L"missing (3x2/4x2 disabled)");

    if (applyHookOperations && !Wh_ApplyHookOperations()) {
        Wh_Log(L"Failed to apply SnapLayout.dll hook operations");
        return false;
    }

    return true;
}

void HandleSnapLayoutDllIfLoaded(bool applyHookOperations) {
    if (g_snapLayoutHookClaimed.load()) {
        return;
    }

    if (HMODULE module = GetModuleHandleW(L"SnapLayout.dll")) {
        HookSnapLayoutDll(module, applyHookOperations);
    }
}

HMODULE WINAPI LoadLibraryExW_Hook(LPCWSTR lpLibFileName,
                                   HANDLE hFile,
                                   DWORD dwFlags) {
    HMODULE module = LoadLibraryExW_Original(lpLibFileName, hFile, dwFlags);

    if (module && !g_snapLayoutHookClaimed.load()) {
        // Don't depend on the filename passed to LoadLibraryExW; re-check the
        // actual process module list after a successful library load.
        HandleSnapLayoutDllIfLoaded(true);
    }

    return module;
}

void LoadSettings() {
    for (SIZE_T i = 0; i < ARRAYSIZE(kGrids); i++) {
        g_gridEnabled[i] = Wh_GetIntSetting(kGridSettings[i]) != 0;
    }
}

}  // namespace

// -----------------------------------------------------------------------------
// Windhawk lifecycle
// -----------------------------------------------------------------------------

BOOL Wh_ModInit() {
#if defined(_M_ARM64) || defined(__aarch64__)
    // Layouts_Hook models the MSVC x64 ABI for a member function returning
    // std::vector by value; native ARM64 passes the indirect result in x8.
    Wh_Log(L"ARM64 is not supported by this mod");
    return FALSE;
#endif

    Wh_Log(L">");

    LoadSettings();

    if (HMODULE snapLayoutModule = GetModuleHandleW(L"SnapLayout.dll")) {
        return HookSnapLayoutDll(snapLayoutModule, false);
    }

    HMODULE kernelBaseModule = GetModuleHandleW(L"kernelbase.dll");
    if (!kernelBaseModule) {
        Wh_Log(L"Failed to get kernelbase.dll");
        return FALSE;
    }

    auto pLoadLibraryExW = reinterpret_cast<decltype(&LoadLibraryExW)>(
        GetProcAddress(kernelBaseModule, "LoadLibraryExW"));
    if (!pLoadLibraryExW) {
        Wh_Log(L"Failed to resolve kernelbase!LoadLibraryExW");
        return FALSE;
    }

    if (!WindhawkUtils::SetFunctionHook(pLoadLibraryExW, LoadLibraryExW_Hook,
                                        &LoadLibraryExW_Original)) {
        Wh_Log(L"Failed to hook kernelbase!LoadLibraryExW");
        return FALSE;
    }

    Wh_Log(L"SnapLayout.dll isn't loaded yet; waiting for Windows to load it");
    return TRUE;
}

void Wh_ModAfterInit() {
    Wh_Log(L">");
    HandleSnapLayoutDllIfLoaded(true);
}

void Wh_ModSettingsChanged() {
    Wh_Log(L">");
    // Applied the next time a picker or the Snap Bar loads its layouts.
    LoadSettings();
}
