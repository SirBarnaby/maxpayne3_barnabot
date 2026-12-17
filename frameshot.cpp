#include "frameshot.h"

#include <windows.h>

#include <d3d11.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "film.h"
#include "framegrab.h"
#include "gamecode.h"
#include "lab.h"
#include "log.h"

namespace kex {

namespace {

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);

const int kPresentEntry = 8;
const DWORD kCheckEveryMs = 300;
const DWORD kPaceMs = 40;  // lab option "pace": at most about 25 frames a second
const DWORD kPictureLatestMs = 2500, kReportEveryMs = 10000, kFindEveryMs = 200;
const int kPictureAfterFrames = 8, kChangesPerReport = 6, kFindTries = 3000;
const DWORD kFindBudgetMs = 60;
// Where the game (exe sha256 7c66f879...) keeps its swap chain pointer, as an offset in its image.
const uintptr_t kKnownPlaces[] = {0x11CF35AC};

// The game's swap chain gets its own copy of the system's function table, with Present replaced. The system's
// table itself stays as it is: other programs (Steam's overlay) put their own Present into that one and put it back
// when it changes, and two stand-ins in one table entry ended up calling each other until the game's stack ran out
// (2026-11-29, twice in a row at start). The stand-in calls whatever the system's table holds at that moment.
const int kTableEntries = 64;
void* g_ownTable[kTableEntries + 1] = {};  // one entry before the table goes along (compilers keep a note there)
void** g_systemTable = nullptr;
bool g_ready = false;
const int kDeepest = 6;  // Present inside Present deeper than this is a loop: it is cut, not followed
DWORD g_lastCheck = 0;
char g_wanted[48] = "";
DWORD g_wantedSince = 0, g_lastReport = 0, g_thread = 0;
int g_drawn = 0, g_asked = 0, g_changes = 0, g_wantedFrames = 0;
HRESULT g_lastResult = S_OK;
bool g_keep = false, g_report = false, g_flush = true;
bool g_failed = false;
DWORD g_paceMs = 0;
char g_folder[MAX_PATH] = "";

template <typename T>
void Release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

// Reads a waiting request; the next drawn frame is saved.
void CheckRequest() {
    char path[MAX_PATH + 40];
    snprintf(path, sizeof path, "%sMP3Kex.shot", g_folder);
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) return;
    char name[48] = "";
    if (FILE* f = fopen(path, "rb")) {
        const size_t got = fread(name, 1, sizeof name - 1, f);
        fclose(f);
        name[got] = 0;
    }
    DeleteFileA(path);
    size_t keep = 0;
    for (const char* c = name; *c; ++c)
        if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '_') name[keep++] = *c;
    name[keep] = 0;
    snprintf(g_wanted, sizeof g_wanted, "%s", keep ? name : "frame");
}

// A window that is off the screen is "covered" to the system. A game told so stops drawing and only asks now and then
// whether it is still covered. With the lab option "keepdrawing" the game is never told.
void PushThrough(IDXGISwapChain* chain) {
    ID3D11Device* device = nullptr;
    if (FAILED(chain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&device))) || !device) return;
    ID3D11DeviceContext* context = nullptr;
    device->GetImmediateContext(&context);
    if (context) {
        context->Flush();
        context->Release();
    }
    device->Release();
}

HRESULT STDMETHODCALLTYPE PresentHook(IDXGISwapChain* chain, UINT sync, UINT flags) {
    const DWORD now = GetTickCount();
    const bool asking = (flags & DXGI_PRESENT_TEST) != 0;
    asking ? ++g_asked : ++g_drawn;
    if (!g_wanted[0] && now - g_lastCheck >= kCheckEveryMs) {
        g_lastCheck = now;
        CheckRequest();
        if (g_wanted[0]) g_wantedSince = now, g_wantedFrames = 0;
    }
    if (!asking) FilmFrame(chain, g_folder);
    // A covered game shows only black frames. While a picture is wanted it is told it is not covered (below), and the
    // picture is taken a few frames later, when it has drawn its real picture again.
    if (g_wanted[0]) {
        if (!asking) ++g_wantedFrames;
        const bool late = now - g_wantedSince >= kPictureLatestMs;
        if (g_wantedFrames > kPictureAfterFrames || late) {
            if (late) Log("picture '%s': the game drew only %d frame(s) in %lu ms", g_wanted, g_wantedFrames, static_cast<unsigned long>(kPictureLatestMs));
            SaveFrame(chain, g_folder, g_wanted);
            g_wanted[0] = 0;
        }
    }
    static thread_local int depth = 0;
    if (depth >= kDeepest) {
        static bool told = false;
        if (!told) Log("pictures: Present was called from inside itself %d deep; the loop is cut (the system's table entry is %p)", depth, g_systemTable[kPresentEntry]);
        told = true;
        return S_OK;
    }
    ++depth;
    HRESULT result = reinterpret_cast<PresentFn>(g_systemTable[kPresentEntry])(chain, sync, flags);
    --depth;
    const bool period = now - g_lastReport >= kReportEveryMs;
    if (period) g_changes = 0;
    bool report = period;
    if (!report && (result != g_lastResult || GetCurrentThreadId() != g_thread)) {
        ++g_changes;
        report = g_changes <= kChangesPerReport;
    }
    if (report) {
        if (g_report)
            Log("frames: in the last %lu ms %d drawn, %d only asked; this one: flags 0x%X, answer 0x%08lX, thread %lu",
                static_cast<unsigned long>(now - g_lastReport), g_drawn, g_asked, flags, static_cast<unsigned long>(result), GetCurrentThreadId());
        g_lastReport = now, g_drawn = g_asked = 0, g_lastResult = result, g_thread = GetCurrentThreadId();
    }
    if ((g_keep || g_wanted[0]) && result == DXGI_STATUS_OCCLUDED) {
        result = S_OK;
        // A frame the system did not show is not pushed through to the graphics card either. Left like that, the
        // game's drawing piled up in a match until the game stopped with its own "driver unresponsive" error.
        if (g_flush && !asking) PushThrough(chain);
    }
    if (g_paceMs && !asking) Sleep(g_paceMs);
    return result;
}

// The game's own swap chain, found without making a second Direct3D device (doing that from the plugin ended the game
// several times). The game keeps the pointer in its data; a swap chain is an object of the system's dxgi library that
// answers to the swap chain interface. Returns it with a reference held, or nullptr.
struct Range {
    uintptr_t from = 0, to = 0;
    bool Has(uintptr_t p) const { return p >= from && p < to; }
};

Range ImageRange(HMODULE image) {
    Range range;
    if (!image) return range;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const uint8_t*>(image) + dos->e_lfanew);
    range.from = reinterpret_cast<uintptr_t>(image);
    range.to = range.from + nt->OptionalHeader.SizeOfImage;
    return range;
}

// Readable committed memory, with the last answer remembered (neighbouring pointers ask about the same region).
bool Readable(uintptr_t p, size_t size) {
    static uintptr_t from = 0, to = 0;
    static bool ok = false;
    if (p >= from && p + size <= to) return ok;
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery(reinterpret_cast<void*>(p), &info, sizeof info)) return false;
    from = reinterpret_cast<uintptr_t>(info.BaseAddress), to = from + info.RegionSize;
    const DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    ok = info.State == MEM_COMMIT && (info.Protect & readable) && !(info.Protect & PAGE_GUARD);
    return ok && p + size <= to;
}

// The swap chain a pointer-sized place in the game's data points to, or nullptr.
IDXGISwapChain* ChainAt(uintptr_t at, const Range& game, const Range& dxgi) {
    const uintptr_t object = *reinterpret_cast<const uintptr_t*>(at);
    if (object < 0x10000 || (object & 3) || game.Has(object) || dxgi.Has(object) || !Readable(object, 4)) return nullptr;
    const uintptr_t table = *reinterpret_cast<const uintptr_t*>(object);
    if (!dxgi.Has(table) || (table & 3) || !Readable(table, 12)) return nullptr;
    const uintptr_t* entries = reinterpret_cast<const uintptr_t*>(table);
    if (!dxgi.Has(entries[0]) || !dxgi.Has(entries[1]) || !dxgi.Has(entries[2])) return nullptr;
    IDXGISwapChain* chain = nullptr;
    if (FAILED(reinterpret_cast<IUnknown*>(object)->QueryInterface(__uuidof(IDXGISwapChain), reinterpret_cast<void**>(&chain)))) return nullptr;
    return chain;
}

// Looks first where the pointer was found before, then goes on through the game's data from where the last call
// stopped, for at most kFindBudgetMs a call (the whole of it is hundreds of megabytes and takes over a minute).
IDXGISwapChain* FindSwapChain(uintptr_t* where) {
    const Range dxgi = ImageRange(GetModuleHandleA("dxgi.dll"));
    HMODULE exe = GetModuleHandleA(nullptr);
    const Range game = ImageRange(exe);
    if (!dxgi.to || !game.to) return nullptr;
    for (uintptr_t known : kKnownPlaces) {
        const uintptr_t at = game.from + known;
        if (!IsGameMemory(reinterpret_cast<void*>(at), 4)) continue;
        if (IDXGISwapChain* chain = ChainAt(at, game, dxgi)) {
            *where = at;
            return chain;
        }
    }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(exe);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const uint8_t*>(exe) + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* sections = IMAGE_FIRST_SECTION(nt);
    static int index = 0;
    static uintptr_t resume = 0;
    const DWORD started = GetTickCount();
    for (; index < nt->FileHeader.NumberOfSections; ++index, resume = 0) {
        const IMAGE_SECTION_HEADER* section = sections + index;
        if (!(section->Characteristics & IMAGE_SCN_MEM_WRITE) || (section->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        const uintptr_t from = game.from + section->VirtualAddress, to = from + (section->Misc.VirtualSize & ~3u);
        for (uintptr_t at = resume ? resume : from; at < to; at += 4) {
            if ((at & 0xFFF) == 0 || at == from) {
                if (GetTickCount() - started >= kFindBudgetMs) {
                    resume = at;
                    return nullptr;
                }
                if (!IsReadableMemory(reinterpret_cast<void*>(at & ~uintptr_t(0xFFF)), 0x1000)) {
                    at = (at | 0xFFF) - 3;
                    continue;
                }
            }
            if (IDXGISwapChain* chain = ChainAt(at, game, dxgi)) {
                *where = at;
                return chain;
            }
        }
    }
    index = 0;  // the whole of it seen: start again next time (the game may not have made its swap chain yet)
    return nullptr;
}

}  // namespace

bool FrameShotReady() { return g_ready; }
void FrameShotSetKeep(bool on) { g_keep = on; }
void FrameShotSetFlush(bool on) { g_flush = on; }
void FrameShotSetPace(unsigned ms) { g_paceMs = ms > 500 ? 500 : ms; }

void FrameShotTick() {
    static DWORD lastTry = 0;
    static int tries = 0;
    const DWORD now = GetTickCount();
    if (g_ready || g_failed || !LabOption("frames") || now - lastTry < kFindEveryMs) return;
    lastTry = now;
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCSTR>(&FrameShotTick), &self);
    GetModuleFileNameA(self, g_folder, sizeof g_folder);
    if (char* slash = strrchr(g_folder, '\\')) slash[1] = 0;

    uintptr_t where = 0;
    IDXGISwapChain* chain = FindSwapChain(&where);
    const DWORD took = GetTickCount() - now;
    if (!chain) {
        if (++tries >= kFindTries) {
            g_failed = true;
            Log("pictures: not available, the game's swap chain was not found (%d looks, the last took %lu ms)", tries, static_cast<unsigned long>(took));
        }
        return;
    }
    g_paceMs = LabOption("pace") ? kPaceMs : 0;
    g_keep = LabOption("keepdrawing");
    g_report = LabOption("framediag");
    // The chain's own table: a copy of the system's, with the stand-in for Present.
    void*** tableOfChain = reinterpret_cast<void***>(chain);
    void** systemTable = *tableOfChain;
    if (IsReadableMemory(systemTable - 1, sizeof g_ownTable) && IsWritableMemory(tableOfChain, sizeof(void*))) {
        memcpy(g_ownTable, systemTable - 1, sizeof g_ownTable);
        g_ownTable[1 + kPresentEntry] = reinterpret_cast<void*>(&PresentHook);
        g_systemTable = systemTable;
        *tableOfChain = g_ownTable + 1;
        g_ready = true;
    }
    chain->Release();
    g_failed = !g_ready;
    HMODULE owner = nullptr;
    char ownerName[MAX_PATH] = "?";
    if (g_ready && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                      reinterpret_cast<LPCSTR>(g_systemTable[kPresentEntry]), &owner)) {
        GetModuleFileNameA(owner, ownerName, sizeof ownerName);
    }
    const char* ownerFile = strrchr(ownerName, '\\');
    Log(g_ready ? "pictures: ready (write a name into MP3Kex.shot); swap chain kept by the game at exe+0x%lX, this look took %lu ms; the system's Present is in %s"
                : "pictures: not available, the swap chain's table could not be replaced (exe+0x%lX, %lu ms)",
        static_cast<unsigned long>(where - reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr))), static_cast<unsigned long>(took),
        ownerFile ? ownerFile + 1 : ownerName);
}

}  // namespace kex
