#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "source.h"
#include <audioclient.h>
#include <chrono>
#include <future>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <propsys.h>
#include <thread>
#include <windows.h>
#include <wrl/client.h>

namespace avf {
namespace {
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;
void verify(HRESULT hr, const char *message) {
  if (FAILED(hr))
    throw Error(AVF_ERROR_IO, message, hr);
}
struct Apartment {
  HRESULT status = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  Apartment() {
    if (status != RPC_E_CHANGED_MODE)
      verify(status, "initialize COM");
  }
  ~Apartment() {
    if (SUCCEEDED(status))
      CoUninitialize();
  }
};
struct TaskFree {
  void operator()(void *p) const { CoTaskMemFree(p); }
};
ComPtr<IMMDeviceEnumerator> enumerator() {
  ComPtr<IMMDeviceEnumerator> result;
  verify(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                          IID_PPV_ARGS(&result)),
         "create audio device enumerator");
  return result;
}
std::wstring endpoint_id(IMMDevice *d) {
  LPWSTR raw = nullptr;
  verify(d->GetId(&raw), "get endpoint ID");
  std::unique_ptr<wchar_t, TaskFree> owner(raw);
  return raw;
}
std::string utf8(const wchar_t *text) {
  int n =
      WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
  require(n > 0, "invalid endpoint name");
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, text, -1, s.data(), n, nullptr, nullptr);
  s.pop_back();
  return s;
}
std::wstring wide(const char *text) {
  int n =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
  require(n > 1, "invalid endpoint ID");
  std::wstring s(n, L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, s.data(), n);
  s.pop_back();
  return s;
}
AvfAudioFormat describe_mix(const WAVEFORMATEX &f) {
  DWORD tag = f.wFormatTag;
  uint64_t mask = 0;
  if (tag == WAVE_FORMAT_EXTENSIBLE) {
    require(f.cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX),
            "invalid WASAPI mix format");
    const auto &ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE &>(f);
    tag = ext.SubFormat.Data1;
    mask = ext.dwChannelMask;
  }
  int type = AVF_SAMPLE_FMT_AUTO;
  if (tag == WAVE_FORMAT_IEEE_FLOAT && f.wBitsPerSample == 32)
    type = AVF_SAMPLE_FMT_F32;
  if (tag == WAVE_FORMAT_PCM) {
    if (f.wBitsPerSample == 16)
      type = AVF_SAMPLE_FMT_S16;
    if (f.wBitsPerSample == 32)
      type = AVF_SAMPLE_FMT_S32;
  }
  require(type && f.nBlockAlign == f.nChannels * (f.wBitsPerSample / 8),
          "unsupported WASAPI mix format", AVF_ERROR_UNSUPPORTED);
  return {type, AVF_LAYOUT_INTERLEAVED, int(f.nSamplesPerSec), f.nChannels,
          mask};
}

class WasapiSource final : public CaptureSource {
  std::thread worker;
  std::promise<void> ready;

public:
  explicit WasapiSource(const AvfCaptureOptions &settings) {
    auto started = ready.get_future();
    worker = std::thread([this, settings] {
      try {
        run(settings);
      } catch (const Error &e) {
        report(e.what(), e.native);
      } catch (...) {
        report("WASAPI capture failed", 0);
      }
    });
    try {
      started.get();
    } catch (...) {
      worker.join();
      throw;
    }
  }
  ~WasapiSource() override { stop(); }
  void stop() noexcept override {
    if (queue)
      queue->stop();
    if (worker.joinable())
      worker.join();
  }

private:
  bool running = false;
  void report(const char *text, int code) noexcept {
    if (running)
      queue->fail(text, code);
    else
      ready.set_exception(std::current_exception());
  }
  void run(AvfCaptureOptions o) {
    Apartment apartment;
    auto devices = enumerator();
    auto flow = o.source == AVF_CAPTURE_SYSTEM ? eRender : eCapture;
    ComPtr<IMMDevice> device;
    const bool follow_default = !o.device_id;
    if (follow_default)
      verify(devices->GetDefaultAudioEndpoint(flow, eMultimedia, &device),
             "get default audio endpoint");
    else {
      verify(devices->GetDevice(wide(o.device_id).c_str(), &device),
             "open endpoint");
      ComPtr<IMMEndpoint> endpoint;
      verify(device.As(&endpoint), "query endpoint");
      verify(endpoint->GetDataFlow(&flow), "query endpoint direction");
    }
    auto id = endpoint_id(device.Get());
    ComPtr<IAudioClient> client;
    verify(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                            reinterpret_cast<void **>(client.GetAddressOf())),
           "activate audio client");
    WAVEFORMATEX *raw = nullptr;
    verify(client->GetMixFormat(&raw), "get mix format");
    std::unique_ptr<WAVEFORMATEX, TaskFree> mix(raw);
    auto format = describe_mix(*raw);
    queue = std::make_shared<CaptureQueue>(format, o.buffer_ms);
    DWORD flags = flow == eRender ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0;
    verify(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 1000000, 0, raw,
                              nullptr),
           "initialize shared audio capture");
    ComPtr<IAudioCaptureClient> capture;
    verify(client->GetService(IID_PPV_ARGS(&capture)), "open capture service");
    verify(client->Start(), "start audio capture");
    running = true;
    ready.set_value();
    auto last = Clock::now(), check_device = last;
    while (!queue->stopped()) {
      UINT32 n = 0;
      verify(capture->GetNextPacketSize(&n), "audio endpoint disconnected");
      if (n) {
        BYTE *data = nullptr;
        DWORD state = 0;
        verify(capture->GetBuffer(&data, &n, &state, nullptr, nullptr),
               "get audio packet");
        const uint8_t *plane = data;
        if (state & AUDCLNT_BUFFERFLAGS_SILENT)
          queue->silence(n);
        else if (data)
          queue->push(&plane, n);
        verify(capture->ReleaseBuffer(n), "release audio packet");
        last = Clock::now();
      } else {
        // Loopback endpoints may deliver no packets at all while idle.
        auto now = Clock::now();
        if (flow == eRender && now - last >= std::chrono::milliseconds(30)) {
          auto frames =
              std::chrono::duration_cast<std::chrono::microseconds>(now - last)
                  .count() *
              format.sample_rate / 1000000;
          queue->silence(size_t(frames));
          last = now;
        }
        if (follow_default &&
            now - check_device >= std::chrono::milliseconds(500)) {
          ComPtr<IMMDevice> current;
          verify(devices->GetDefaultAudioEndpoint(flow, eMultimedia, &current),
                 "default endpoint unavailable");
          require(endpoint_id(current.Get()) == id,
                  "default endpoint changed; reopen capture", AVF_ERROR_IO);
          check_device = now;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
      }
    }
    client->Stop();
  }
};
} // namespace
std::unique_ptr<CaptureSource> open_capture(const AvfCaptureOptions &o) {
  return std::make_unique<WasapiSource>(o);
}
void capture_devices(AvfCaptureVisitor visit, void *user) {
  Apartment apartment;
  auto devices = enumerator();
  // PKEY_Device_FriendlyName, avoiding a dependency on the property key
  // library.
  const PROPERTYKEY friendly = {
      {0xa45c254e,
       0xdf1c,
       0x4efd,
       {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}},
      14};
  for (auto flow : {eRender, eCapture}) {
    ComPtr<IMMDeviceCollection> list;
    verify(devices->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &list),
           "enumerate endpoints");
    UINT count = 0;
    verify(list->GetCount(&count), "count endpoints");
    for (UINT i = 0; i < count; ++i) {
      ComPtr<IMMDevice> device;
      verify(list->Item(i, &device), "get endpoint");
      auto id = utf8(endpoint_id(device.Get()).c_str());
      ComPtr<IPropertyStore> props;
      verify(device->OpenPropertyStore(STGM_READ, &props),
             "read endpoint properties");
      PROPVARIANT value{};
      verify(props->GetValue(friendly, &value), "get endpoint name");
      std::string name;
      try {
        name =
            value.vt == VT_LPWSTR && value.pwszVal ? utf8(value.pwszVal) : id;
      } catch (...) {
        PropVariantClear(&value);
        throw;
      }
      PropVariantClear(&value);
      visit(flow == eRender ? AVF_CAPTURE_SYSTEM : AVF_CAPTURE_MICROPHONE,
            id.c_str(), name.c_str(), user);
    }
  }
}
} // namespace avf
