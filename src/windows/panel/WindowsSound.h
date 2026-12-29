// Keeps Windows' own sound at the unit's sample rate. M-Audio's driver writes a new rate straight into the registry; Windows 11's sound engine does not notice, goes on at the old one, and the driver then
// refuses every program that plays through Windows (docs/re/notes/R40-windows-sound.md). Here Windows is told as its own Sound settings do it: IPolicyConfig, which Microsoft does not document.
#pragma once
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <initializer_list>

struct __declspec(uuid("870af99c-171d-4f9e-af0d-e63df40c2bc9")) PolicyConfigClient;
struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8")) IPolicyConfig : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR id, WAVEFORMATEX** f) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR id, BOOL standard, WAVEFORMATEX** f) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR id) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR id, WAVEFORMATEX* device, WAVEFORMATEX* mix) = 0;
};

inline void windowsSoundFollows(DWORD rate) {
    using Microsoft::WRL::ComPtr; const PROPERTYKEY unit = {{0xb3f8fa53, 0x0004, 0x438e, {0x90, 0x03, 0x51, 0xa4, 0x6e, 0x13, 0x9b, 0xfc}}, 6};      // the name of the unit an end point belongs to
    ComPtr<IMMDeviceEnumerator> all; ComPtr<IMMDeviceCollection> list; ComPtr<IPolicyConfig> policy; UINT n = 0;
    if (!rate || FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&all))) || FAILED(CoCreateInstance(__uuidof(PolicyConfigClient), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&policy)))
        || FAILED(all->EnumAudioEndpoints(eAll, DEVICE_STATE_ACTIVE, &list)) || FAILED(list->GetCount(&n))) return;
    for (UINT i = 0; i < n; i++) {
        ComPtr<IMMDevice> device; ComPtr<IPropertyStore> store; ComPtr<IAudioClient> client; PROPVARIANT name; PropVariantInit(&name); PWSTR id = nullptr; WAVEFORMATEX *now = nullptr, *own = nullptr;
        if (FAILED(list->Item(i, &device)) || FAILED(device->OpenPropertyStore(STGM_READ, &store)) || FAILED(store->GetValue(unit, &name))) continue;
        const bool ours = name.vt == VT_LPWSTR && wcsstr(name.pwszVal, L"M-Audio Fast Track Pro"); PropVariantClear(&name);
        if (ours && SUCCEEDED(device->GetId(&id)) && SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)) && SUCCEEDED(client->GetMixFormat(&now)) && now->nSamplesPerSec != rate
            && SUCCEEDED(policy->GetDeviceFormat(id, FALSE, &own)) && own) {
            for (WAVEFORMATEX* f : {own, now}) { f->nSamplesPerSec = rate; f->nAvgBytesPerSec = rate * f->nBlockAlign; }
            policy->SetDeviceFormat(id, own, now);
        }
        CoTaskMemFree(id); CoTaskMemFree(now); CoTaskMemFree(own);
    }
}
