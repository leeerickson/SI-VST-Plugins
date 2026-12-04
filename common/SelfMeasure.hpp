// Room EQ self-contained measurement.
//
// When the user picks a mic inside the plugin, Room EQ no longer depends on the host
// running audio: it plays the pink noise through a system output device itself and
// captures the mic itself, running its own RoomEqEngine on the output device's thread.
// The host-side engine keeps applying the correction EQ during normal playback.
//
// The UI talks to this object directly (DPF direct access), so Measure, Test noise
// and the meters work while the host transport is stopped.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>
#include "RoomParams.hpp"

class MicCapture;
class SpeakerOutput;
namespace afx { class RoomEqEngine; namespace roomfit { struct Fit; } }
class RoomWorker;

class SelfMeasure {
public:
    SelfMeasure();
    ~SelfMeasure();

    // ---- configuration (non-real-time threads) ----
    // micName empty = self mode off. spkName empty = system default output.
    void setDevices(const std::string& micName, const std::string& spkName);
    void setHostParams(const float* params) { fHost = params; }   // settings + EQ bands to mirror
    void setMicCal(const float* grid);                           // on the measurement grid; nullptr = none
    void setFit(const afx::roomfit::Fit& f);                     // the correction, for the test noise
    void setHostEngine(afx::RoomEqEngine* e) { fHostEngine = e; }

    // ---- UI ----
    bool  active() const { return fActive.load(); }
    void  requestMeasure(bool verify = false) { fVerifyReq = verify; fMeasureReq.fetch_add(1); }
    void  cancelMeasure()  { fCancelReq = true; }
    void  setTestNoise(bool on) { fTestNoise = on; }
    bool  testNoise() const { return fTestNoise.load(); }
    int   status() const;
    float progress() const;
    float micLevel() const;
    // where the newest measurement lives: our own engine when a mic is chosen here, else the host's
    const afx::RoomEqEngine* results() const { return active() ? fEngine : fHostEngine; }
    int   micStatus() const;
    int   speakerStatus() const;

    // plugin instance <-> SelfMeasure lookup for the UI (key = DPF plugin instance pointer)
    static void registerFor(void* key, SelfMeasure* self);
    static void unregister(void* key);
    static SelfMeasure* lookup(void* key);

    // output device thread
    void fill(float* interleaved, uint32_t frames);

    static constexpr double kRate = 48000.0;

private:
    MicCapture* fMic;
    SpeakerOutput* fSpk;
    afx::RoomEqEngine* fEngine;
    RoomWorker* fWorker;
    afx::RoomEqEngine* fHostEngine = nullptr;
    const float* fHost = nullptr;
    std::atomic<bool> fActive { false }, fTestNoise { false }, fCancelReq { false }, fVerifyReq { false };
    std::atomic<uint32_t> fMeasureReq { 0 };
    uint32_t fLastReq = 0;
    bool fMirror[kRoomParamCount] = {};   // which host params to copy into our engine
    std::vector<float> fMicBuf, fZero, fL, fR;
};
