#include "film.h"

#include <windows.h>

#include <wincodec.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>

#include "framegrab.h"
#include "log.h"

namespace kex {

namespace {

const DWORD kLookEveryMs = 300;                  // how often the request file is looked for
const DWORD kEveryLeastMs = 100, kEveryMostMs = 2000, kEveryDefaultMs = 250;
const size_t kWaitingMost = 8;                   // pictures waiting for the side thread; more are dropped
const DWORD kReportEveryMs = 30000;
const float kJpegQuality = 0.72f;

struct Picture {
    RawFrame frame;  // (made half size and BGR on the side thread)
    char path[MAX_PATH + 64] = "";
};

CRITICAL_SECTION g_lock;
HANDLE g_wake = nullptr;
std::deque<Picture> g_waiting;
bool g_started = false;

// The film asked for: its folder and its pace; empty name when none.
char g_name[40] = "";
DWORD g_everyMs = kEveryDefaultMs, g_lastLook = 0, g_lastFrame = 0, g_lastReport = 0;
// frames.txt in the film's folder: "<picture file> <GetTickCount when the frame was drawn>", so a match log written by
// the same clock (spectate.inc's match.txt) can be laid beside the pictures exactly.
FILE* g_frames = nullptr;
int g_number = 0;
// (For the log: pictures taken, dropped, not written, and the game's time spent copying frames.)
long g_taken = 0, g_dropped = 0;
volatile LONG g_failed = 0;  // (the side thread counts here too)
double g_grabMs = 0;
FrameCopier g_copier;

bool WriteJpeg(IWICImagingFactory* factory, const Picture& picture, std::vector<uint8_t>& bgr) {
    UINT width = 0, height = 0;
    HalfBgr(picture.frame, bgr, width, height);
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2* options = nullptr;
    bool ok = false;
    wchar_t wide[MAX_PATH + 64];
    MultiByteToWideChar(CP_ACP, 0, picture.path, -1, wide, MAX_PATH + 64);
    do {
        if (FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(wide, GENERIC_WRITE))) break;
        if (FAILED(factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder))) break;
        if (FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache))) break;
        if (FAILED(encoder->CreateNewFrame(&frame, &options))) break;
        PROPBAG2 name{};
        name.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT value;
        VariantInit(&value);
        value.vt = VT_R4;
        value.fltVal = kJpegQuality;
        if (options) options->Write(1, &name, &value);
        if (FAILED(frame->Initialize(options))) break;
        if (FAILED(frame->SetSize(width, height))) break;
        WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
        if (FAILED(frame->SetPixelFormat(&format)) || format != GUID_WICPixelFormat24bppBGR) break;
        const UINT stride = width * 3;
        if (FAILED(frame->WritePixels(height, stride, stride * height, bgr.data()))) break;
        ok = SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    } while (false);
    if (options) options->Release();
    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    return ok;
}

DWORD WINAPI Writer(LPVOID) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, reinterpret_cast<void**>(&factory)))) {
        Log("film: the system's picture encoder is not available; no footage");
        factory = nullptr;
    }
    std::vector<uint8_t> bgr;  // (kept between pictures)
    for (;;) {
        WaitForSingleObject(g_wake, 1000);
        for (;;) {
            Picture picture;
            EnterCriticalSection(&g_lock);
            const bool any = !g_waiting.empty();
            if (any) {
                picture = std::move(g_waiting.front());
                g_waiting.pop_front();
            }
            LeaveCriticalSection(&g_lock);
            if (!any) break;
            if (!factory || !WriteJpeg(factory, picture, bgr)) InterlockedIncrement(&g_failed);
        }
    }
}

void Start() {
    if (g_started) return;
    g_started = true;
    InitializeCriticalSection(&g_lock);
    g_wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    if (HANDLE thread = CreateThread(nullptr, 0, Writer, nullptr, 0, nullptr)) CloseHandle(thread);
}

// True when `written` is before this game process started.
bool Stale(const FILETIME& written) {
    FILETIME created, exited, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return false;
    return CompareFileTime(&written, &created) < 0;
}

// Reads plugins\MP3Kex.film: "<name> <every ms>". The name keeps letters, digits, '-' and '_' only.
void LookForRequest(const char* folder) {
    char path[MAX_PATH + 40];
    snprintf(path, sizeof path, "%sMP3Kex.film", folder);
    char line[96] = "";
    WIN32_FILE_ATTRIBUTE_DATA file;
    if (!g_name[0] && !GetFileAttributesExA(path, GetFileExInfoStandard, &file)) return;  // (the usual case: no film asked for)
    // A request from before this game started is a leftover of a lab game that was closed while filming (r392c took
    // r391c's request over and filmed into its folder from f00001 on): it is taken away, not obeyed.
    if (!g_name[0] && Stale(file.ftLastWriteTime)) {
        DeleteFileA(path);
        Log("film: a request left over from an earlier game was taken away");
        return;
    }
    if (FILE* f = fopen(path, "rb")) {
        const size_t got = fread(line, 1, sizeof line - 1, f);
        fclose(f);
        line[got] = 0;
    }
    char name[40] = "";
    size_t keep = 0;
    const char* c = line;
    for (; *c && *c != ' ' && keep + 1 < sizeof name; ++c) {
        if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '_') name[keep++] = *c;
    }
    name[keep] = 0;
    const long every = strtol(c, nullptr, 10);
    g_everyMs = every >= (long)kEveryLeastMs && every <= (long)kEveryMostMs ? (DWORD)every : kEveryDefaultMs;
    if (strcmp(name, g_name) != 0) {
        if (g_name[0]) Log("film '%s': stopped after %d picture(s)", g_name, g_number);
        if (g_frames) fclose(g_frames), g_frames = nullptr;
        snprintf(g_name, sizeof g_name, "%s", name);
        g_number = 0;
        if (g_name[0]) {
            snprintf(path, sizeof path, "%sshots", folder);
            CreateDirectoryA(path, nullptr);
            snprintf(path, sizeof path, "%sshots\\film", folder);
            CreateDirectoryA(path, nullptr);
            snprintf(path, sizeof path, "%sshots\\film\\%s", folder, g_name);
            CreateDirectoryA(path, nullptr);
            snprintf(path, sizeof path, "%sshots\\film\\%s\\frames.txt", folder, g_name);
            g_frames = fopen(path, "ab");
            // (Unbuffered, 4 short lines a second: the lab stops the game with a kill, and a buffered file lost its
            // last 4 KB, r574c's last 200 pictures.)
            if (g_frames) setvbuf(g_frames, nullptr, _IONBF, 0);
            Start();
            Log("film '%s': a picture every %lu ms at half size (no wait for the graphics card)", g_name, static_cast<unsigned long>(g_everyMs));
        }
    }
}

}  // namespace

void FilmFrame(IDXGISwapChain* chain, const char* folder) {
    const DWORD now = GetTickCount();
    if (now - g_lastLook >= kLookEveryMs) {
        g_lastLook = now;
        LookForRequest(folder);
    }
    if (!g_name[0] && !g_copier.Pending()) return;
    LARGE_INTEGER from, to, rate;
    QueryPerformanceCounter(&from);
    if (g_copier.Pending()) {
        // (The copy asked for on an earlier frame, once the graphics card has made it: the game never waits for it.)
        Picture picture;
        if (!g_copier.Take(picture.frame)) {
            if (g_copier.Pending()) return;  // (not made yet)
            InterlockedIncrement(&g_failed);
        } else if (g_name[0]) {
            snprintf(picture.path, sizeof picture.path, "%sshots\\film\\%s\\f%05d.jpg", folder, g_name, ++g_number);
            if (g_frames) fprintf(g_frames, "f%05d.jpg %lu\n", g_number, static_cast<unsigned long>(g_lastFrame));
            EnterCriticalSection(&g_lock);
            g_waiting.push_back(std::move(picture));
            LeaveCriticalSection(&g_lock);
            ++g_taken;
            SetEvent(g_wake);
        }
    } else if (now - g_lastFrame >= g_everyMs) {
        g_lastFrame = now;
        EnterCriticalSection(&g_lock);
        const bool full = g_waiting.size() >= kWaitingMost;
        LeaveCriticalSection(&g_lock);
        if (full) ++g_dropped;  // (the writer is behind: no copy)
        else if (!g_copier.Start(chain)) InterlockedIncrement(&g_failed);
    } else {
        return;
    }
    QueryPerformanceCounter(&to);
    QueryPerformanceFrequency(&rate);
    g_grabMs += 1000.0 * double(to.QuadPart - from.QuadPart) / double(rate.QuadPart);
    if (now - g_lastReport >= kReportEveryMs) {
        if (g_lastReport) {
            Log("film '%s': %ld picture(s) taken, %ld dropped (the writer was behind), %ld not written; the game spent %.1f ms a picture on them", g_name,
                g_taken, g_dropped, static_cast<long>(g_failed), g_taken ? g_grabMs / double(g_taken) : 0.0);
        }
        g_lastReport = now;
    }
}

}  // namespace kex
