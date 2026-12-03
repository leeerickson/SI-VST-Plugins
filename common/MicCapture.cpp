// Room EQ mic capture (see MicCapture.hpp). miniaudio is compiled here, once.
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#define MA_NO_DECODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#include "thirdparty/miniaudio.h"

#include "MicCapture.hpp"
#include <cstring>
#include <algorithm>

struct MicCapture::Impl {
    ma_context ctx;
    bool ctxOk = false;
    ma_device dev;
    bool devOk = false;
};

static void captureCallback(ma_device* d, void* /*out*/, const void* in, ma_uint32 frames)
{
    if (in != nullptr)
        static_cast<MicCapture*>(d->pUserData)->push(static_cast<const float*>(in), frames);
}

MicCapture::MicCapture()
    : fRing(new float[kSize]()), fImpl(new Impl) {}

MicCapture::~MicCapture()
{
    close();
    delete fImpl;
    delete[] fRing;
}

std::vector<std::string> MicCapture::listDevices()
{
    std::vector<std::string> names;
    ma_context ctx;
    if (ma_context_init(nullptr, 0, nullptr, &ctx) != MA_SUCCESS)
        return names;
    ma_device_info* caps = nullptr; ma_uint32 nCaps = 0;
    ma_device_info* pbs = nullptr;  ma_uint32 nPbs = 0;
    if (ma_context_get_devices(&ctx, &pbs, &nPbs, &caps, &nCaps) == MA_SUCCESS)
        for (ma_uint32 i = 0; i < nCaps; ++i) names.emplace_back(caps[i].name);
    ma_context_uninit(&ctx);
    return names;
}

bool MicCapture::open(const std::string& name, double sampleRate)
{
    close();
    fName = name;
    if (name.empty()) return false;

    if (ma_context_init(nullptr, 0, nullptr, &fImpl->ctx) != MA_SUCCESS) { fStatus = kFailed; return false; }
    fImpl->ctxOk = true;

    ma_device_info* caps = nullptr; ma_uint32 nCaps = 0;
    ma_device_info* pbs = nullptr;  ma_uint32 nPbs = 0;
    const ma_device_id* id = nullptr;
    if (ma_context_get_devices(&fImpl->ctx, &pbs, &nPbs, &caps, &nCaps) == MA_SUCCESS)
        for (ma_uint32 i = 0; i < nCaps; ++i)
            if (name == caps[i].name) { id = &caps[i].id; break; }
    if (id == nullptr) { close(); fName = name; fStatus = kFailed; return false; }

    ma_device_config cfg = ma_device_config_init(ma_device_type_capture);
    cfg.capture.pDeviceID = id;
    cfg.capture.format    = ma_format_f32;
    cfg.capture.channels  = 1;                       // miniaudio downmixes for us
    cfg.capture.shareMode = ma_share_mode_shared;    // Audition / Windows can still use the mic
    cfg.sampleRate        = (ma_uint32)(sampleRate > 0 ? sampleRate : 48000);   // resampled to the host rate
    cfg.dataCallback      = captureCallback;
    cfg.pUserData         = this;

    if (ma_device_init(&fImpl->ctx, &cfg, &fImpl->dev) != MA_SUCCESS) { close(); fName = name; fStatus = kFailed; return false; }
    fImpl->devOk = true;
    fWrite = 0; fRead = 0;
    if (ma_device_start(&fImpl->dev) != MA_SUCCESS) { close(); fName = name; fStatus = kFailed; return false; }
    fStatus = kRunning;
    return true;
}

void MicCapture::close()
{
    fStatus = kOff;
    if (fImpl->devOk) { ma_device_uninit(&fImpl->dev); fImpl->devOk = false; }
    if (fImpl->ctxOk) { ma_context_uninit(&fImpl->ctx); fImpl->ctxOk = false; }
    fName.clear();
}

void MicCapture::push(const float* src, uint32_t n)
{
    uint32_t w = fWrite.load(std::memory_order_relaxed);
    for (uint32_t i = 0; i < n; ++i) fRing[(w + i) & (kSize - 1)] = src[i];
    fWrite.store(w + n, std::memory_order_release);
}

void MicCapture::read(float* dst, uint32_t n)
{
    const uint32_t w = fWrite.load(std::memory_order_acquire);
    uint32_t r = fRead.load(std::memory_order_relaxed);
    uint32_t avail = w - r;
    // keep at most ~4 blocks of latency; if the device runs ahead, skip the oldest audio
    const uint32_t maxLag = std::max<uint32_t>(4096u, n * 4u);
    if (avail > maxLag) { r = w - maxLag; avail = maxLag; }
    const uint32_t take = std::min(avail, n);
    for (uint32_t i = 0; i < take; ++i) dst[i] = fRing[(r + i) & (kSize - 1)];
    for (uint32_t i = take; i < n; ++i) dst[i] = 0.f;
    fRead.store(r + take, std::memory_order_relaxed);
}

// ---------------------------------------------------------------------------
// SpeakerOutput

struct SpeakerOutput::Impl {
    ma_context ctx;
    bool ctxOk = false;
    ma_device dev;
    bool devOk = false;
};

static void playbackCallback(ma_device* d, void* out, const void* /*in*/, ma_uint32 frames)
{
    static_cast<SpeakerOutput*>(d->pUserData)->fillFromDevice(static_cast<float*>(out), frames);
}

SpeakerOutput::SpeakerOutput() : fImpl(new Impl) {}
SpeakerOutput::~SpeakerOutput() { close(); delete fImpl; }

std::vector<std::string> SpeakerOutput::listDevices()
{
    std::vector<std::string> names;
    ma_context ctx;
    if (ma_context_init(nullptr, 0, nullptr, &ctx) != MA_SUCCESS)
        return names;
    ma_device_info* caps = nullptr; ma_uint32 nCaps = 0;
    ma_device_info* pbs = nullptr;  ma_uint32 nPbs = 0;
    if (ma_context_get_devices(&ctx, &pbs, &nPbs, &caps, &nCaps) == MA_SUCCESS)
        for (ma_uint32 i = 0; i < nPbs; ++i) names.emplace_back(pbs[i].name);
    ma_context_uninit(&ctx);
    return names;
}

bool SpeakerOutput::open(const std::string& name, double sampleRate, Fill fill)
{
    close();
    fFill = fill;
    if (ma_context_init(nullptr, 0, nullptr, &fImpl->ctx) != MA_SUCCESS) { fStatus = MicCapture::kFailed; return false; }
    fImpl->ctxOk = true;

    const ma_device_id* id = nullptr;   // nullptr = system default output
    if (!name.empty()) {
        ma_device_info* caps = nullptr; ma_uint32 nCaps = 0;
        ma_device_info* pbs = nullptr;  ma_uint32 nPbs = 0;
        if (ma_context_get_devices(&fImpl->ctx, &pbs, &nPbs, &caps, &nCaps) == MA_SUCCESS)
            for (ma_uint32 i = 0; i < nPbs; ++i)
                if (name == pbs[i].name) { id = &pbs[i].id; break; }
        if (id == nullptr) { close(); fStatus = MicCapture::kFailed; return false; }
    }
    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.pDeviceID = id;
    cfg.playback.format    = ma_format_f32;
    cfg.playback.channels  = 2;
    cfg.playback.shareMode = ma_share_mode_shared;
    cfg.sampleRate         = (ma_uint32)(sampleRate > 0 ? sampleRate : 48000);
    cfg.dataCallback       = playbackCallback;
    cfg.pUserData          = this;
    if (ma_device_init(&fImpl->ctx, &cfg, &fImpl->dev) != MA_SUCCESS) { close(); fStatus = MicCapture::kFailed; return false; }
    fImpl->devOk = true;
    if (ma_device_start(&fImpl->dev) != MA_SUCCESS) { close(); fStatus = MicCapture::kFailed; return false; }
    fStatus = MicCapture::kRunning;
    return true;
}

void SpeakerOutput::close()
{
    fStatus = MicCapture::kOff;
    if (fImpl->devOk) { ma_device_uninit(&fImpl->dev); fImpl->devOk = false; }
    if (fImpl->ctxOk) { ma_context_uninit(&fImpl->ctx); fImpl->ctxOk = false; }
}
