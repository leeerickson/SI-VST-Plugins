// Room EQ: capture a measurement mic directly from the system (WASAPI on Windows),
// so the host does not need any sidechain routing.
//
// The capture runs on miniaudio's own thread and feeds a lock-free single-producer /
// single-consumer ring buffer; the plugin's audio thread pulls from it in run().
// Clock drift between the mic and the host doesn't matter for Room EQ: it compares
// long-term energy per band, so no sample alignment is needed.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>
#include <functional>

class MicCapture {
public:
    enum Status { kOff = 0, kRunning = 1, kFailed = 2 };

    MicCapture();
    ~MicCapture();

    // Names of the system's capture devices (safe to call from the UI thread).
    static std::vector<std::string> listDevices();

    // Open the named capture device (exact name from listDevices) at sampleRate, mono.
    // Not real-time safe: call from a non-audio thread. Returns false on failure.
    bool open(const std::string& name, double sampleRate);
    void close();

    int status() const { return fStatus.load(); }
    const std::string& deviceName() const { return fName; }

    // Audio thread: copy up to n captured samples into dst, zero-filling any shortfall.
    // Keeps latency bounded by dropping old samples if the device runs ahead.
    void read(float* dst, uint32_t n);

    // capture-thread entry (called by the miniaudio callback)
    void push(const float* src, uint32_t n);

private:
    static constexpr uint32_t kSize = 1u << 17;   // ~2.7 s at 48 kHz
    float* fRing;
    std::atomic<uint32_t> fWrite { 0 }, fRead { 0 };
    std::atomic<int> fStatus { kOff };
    std::string fName;
    struct Impl;
    Impl* fImpl;
};

// Plays audio to a system output device (default speakers if name is empty).
// The fill callback runs on miniaudio's thread and writes interleaved stereo floats.
class SpeakerOutput {
public:
    using Fill = std::function<void(float* interleavedStereo, uint32_t frames)>;
    SpeakerOutput();
    ~SpeakerOutput();
    static std::vector<std::string> listDevices();
    bool open(const std::string& name, double sampleRate, Fill fill);   // not real-time safe
    void close();
    int status() const { return fStatus.load(); }    // MicCapture::Status values
    void fillFromDevice(float* out, uint32_t frames) { if (fFill) fFill(out, frames); }
private:
    std::atomic<int> fStatus { 0 };
    Fill fFill;
    struct Impl;
    Impl* fImpl;
};
