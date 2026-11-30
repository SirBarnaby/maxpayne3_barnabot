#include "quiet.h"

#include <windows.h>

#include <audiopolicy.h>
#include <mmdeviceapi.h>

#include <cwchar>

#include "log.h"

namespace kex {

namespace {

// Sets the mute of this program's entry in the Windows volume mixer.
bool SetProgramMute(bool mute) {
    bool done = false;
    HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* devices = nullptr;
    IMMDevice* speakers = nullptr;
    IAudioSessionManager* sessions = nullptr;
    ISimpleAudioVolume* volume = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&devices)) &&
        SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &speakers)) &&
        SUCCEEDED(speakers->Activate(__uuidof(IAudioSessionManager), CLSCTX_ALL, nullptr, (void**)&sessions)) &&
        SUCCEEDED(sessions->GetSimpleAudioVolume(nullptr, FALSE, &volume))) {
        done = SUCCEEDED(volume->SetMute(mute ? TRUE : FALSE, nullptr));
    }
    if (volume) volume->Release();
    if (sessions) sessions->Release();
    if (speakers) speakers->Release();
    if (devices) devices->Release();
    if (SUCCEEDED(init)) CoUninitialize();
    return done;
}

void PathBeside(void* pluginModule, const wchar_t* name, wchar_t out[MAX_PATH]) {
    DWORD len = GetModuleFileNameW((HMODULE)pluginModule, out, MAX_PATH);
    while (len > 0 && out[len - 1] != L'\\') --len;
    swprintf(out + len, MAX_PATH - len, L"%ls", name);
}

bool Exists(const wchar_t* path) { return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES; }

}  // namespace

bool QuietInit(void* pluginModule) {
    wchar_t request[MAX_PATH], note[MAX_PATH];
    PathBeside(pluginModule, L"MP3Kex.quiet", request);
    PathBeside(pluginModule, L"MP3Kex.muted", note);
    bool quiet = Exists(request);
    if (quiet) {
        bool muted = SetProgramMute(true);
        if (muted) CloseHandle(CreateFileW(note, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
        Log("quiet run: asked for by MP3Kex.quiet; game sound %s, no beeps", muted ? "muted" : "could NOT be muted");
    } else if (Exists(note)) {
        bool unmuted = SetProgramMute(false);
        if (unmuted) DeleteFileW(note);
        Log("normal run after a quiet one: game sound %s", unmuted ? "switched back on" : "could NOT be switched back on");
    }
    return quiet;
}

}  // namespace kex
