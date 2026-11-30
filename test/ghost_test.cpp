// Runs under Wine (64-bit build): the background-run module (ghost.cpp) against Wine's DirectInput.
// Checks: the device tables are taken over, the real keyboard is replaced by the lab's key file, buffered events are
// made up for it, the mouse reads as still, and the program's own ClipCursor import is pointed away.
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>

#include <dinput.h>

#include <cstdarg>
#include <cstdio>

#include "../ghost.h"
#include "../lab.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); ++g_failed; } } while (0)

extern "C" void* __imp_ClipCursor;

namespace kex {
void Log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    printf("  log: ");
    vprintf(fmt, args);
    printf("\n");
    va_end(args);
}
bool LabOption(const char* word) { return strcmp(word, "background") == 0; }
void LabPath(const wchar_t* name, wchar_t* out) { swprintf(out, MAX_PATH, L"%ls", name); }
}  // namespace kex

static void WriteKey(const char* text) {
    FILE* f = fopen("MP3Kex.key", "wb");
    fputs(text, f);
    fclose(f);
}

int main() {
    void* realClip = (void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "ClipCursor");
    CHECK(__imp_ClipCursor == realClip);
    kex::GhostInit();
    CHECK(__imp_ClipCursor != realClip);
    RECT r = {0, 0, 10, 10};
    CHECK(ClipCursor(&r) == TRUE);

    IDirectInput8A* input = nullptr;
    HRESULT hr = DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8A, (void**)&input, nullptr);
    printf("DirectInput8Create: 0x%08lX\n", (unsigned long)hr);
    if (FAILED(hr)) { printf("SKIPPED: no DirectInput here\n"); return g_failed != 0; }
    IDirectInputDevice8A *keyboard = nullptr, *mouse = nullptr;
    CHECK(SUCCEEDED(input->CreateDevice(GUID_SysKeyboard, &keyboard, nullptr)));
    CHECK(SUCCEEDED(input->CreateDevice(GUID_SysMouse, &mouse, nullptr)));
    if (!keyboard || !mouse) return 1;
    keyboard->SetDataFormat(&c_dfDIKeyboard);
    mouse->SetDataFormat(&c_dfDIMouse2);
    DIPROPDWORD buffer = {{sizeof(DIPROPDWORD), sizeof(DIPROPHEADER), 0, DIPH_DEVICE}, 16};
    keyboard->SetProperty(DIPROP_BUFFERSIZE, &buffer.diph);
    printf("SetCooperativeLevel (asks for foreground, exclusive): 0x%08lX\n",
           (unsigned long)keyboard->SetCooperativeLevel(GetDesktopWindow(), DISCL_FOREGROUND | DISCL_EXCLUSIVE));
    printf("Acquire: 0x%08lX\n", (unsigned long)keyboard->Acquire());

    unsigned char keys[256];
    memset(keys, 0xFF, sizeof keys);
    CHECK(keyboard->GetDeviceState(sizeof keys, keys) == DI_OK);
    bool anyDown = false;
    for (unsigned char k : keys) anyDown |= k != 0;
    CHECK(!anyDown);

    DIMOUSESTATE2 pointer;
    memset(&pointer, 0xFF, sizeof pointer);
    CHECK(mouse->GetDeviceState(sizeof pointer, &pointer) == DI_OK);
    CHECK(pointer.lX == 0 && pointer.lY == 0 && pointer.rgbButtons[0] == 0);

    printf("the lab asks for Enter (28) for 100 ms\n");
    WriteKey("28 100");
    bool sawDown = false, upAgain = false;
    for (int i = 0; i < 16; ++i) {
        kex::GhostTick();
        keyboard->GetDeviceState(sizeof keys, keys);
        if (keys[28] == 0x80) sawDown = true;
        else if (sawDown) upAgain = true;
        Sleep(25);
    }
    CHECK(sawDown && upAgain);
    CHECK(GetFileAttributesA("MP3Kex.key") == INVALID_FILE_ATTRIBUTES);

    DIDEVICEOBJECTDATA events[8];
    DWORD count = 8;
    CHECK(keyboard->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), events, &count, 0) == DI_OK);
    CHECK(count == 2 && events[0].dwOfs == 28 && events[0].dwData == 0x80 && events[1].dwOfs == 28 && events[1].dwData == 0);
    count = 8;
    CHECK(keyboard->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), events, &count, 0) == DI_OK && count == 0);

    printf("a request that makes no sense is thrown away\n");
    WriteKey("hello");
    kex::GhostTick();
    CHECK(GetFileAttributesA("MP3Kex.key") == INVALID_FILE_ATTRIBUTES);
    keyboard->GetDeviceState(sizeof keys, keys);
    anyDown = false;
    for (unsigned char k : keys) anyDown |= k != 0;
    CHECK(!anyDown);

    printf(g_failed ? "FAILED (%d)\n" : "all ghost checks passed\n", g_failed);
    return g_failed != 0;
}
