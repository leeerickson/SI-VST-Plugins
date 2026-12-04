// Room EQ self-contained measurement (see SelfMeasure.hpp)
#include "SelfMeasure.hpp"
#include "MicCapture.hpp"
#include "RoomEqDSP.hpp"
#include "RoomWorker.hpp"
#include <map>
#include <mutex>

static std::mutex gRegMutex;
static std::map<void*, SelfMeasure*> gRegistry;

void SelfMeasure::registerFor(void* key, SelfMeasure* self) { std::lock_guard<std::mutex> l(gRegMutex); gRegistry[key] = self; }
void SelfMeasure::unregister(void* key) { std::lock_guard<std::mutex> l(gRegMutex); gRegistry.erase(key); }
SelfMeasure* SelfMeasure::lookup(void* key)
{
    std::lock_guard<std::mutex> l(gRegMutex);
    auto it = gRegistry.find(key);
    return it == gRegistry.end() ? nullptr : it->second;
}

static constexpr uint32_t kChunk = 512;

SelfMeasure::SelfMeasure()
    : fMic(new MicCapture), fSpk(new SpeakerOutput), fEngine(new afx::RoomEqEngine), fWorker(nullptr),
      fMicBuf(kChunk), fZero(kChunk, 0.f), fL(kChunk), fR(kChunk)
{
    fEngine->setSampleRate(kRate);
    fWorker = new RoomWorker(fEngine);
    for (uint32_t i = 0; i < (uint32_t)kRoomParamCount; ++i)
        fMirror[i] = i != rMeasure && i != rTestNoise && i != rVerify && !getRoomParamInfo(i).output;
}

SelfMeasure::~SelfMeasure()
{
    fSpk->close();     // stop the callback before freeing what it uses
    fMic->close();
    delete fWorker;    // joins the analysis thread
    delete fEngine;
    delete fSpk;
    delete fMic;
}

void SelfMeasure::setDevices(const std::string& micName, const std::string& spkName)
{
    fActive = false;
    fSpk->close();
    fMic->close();
    if (micName.empty()) return;
    fMic->open(micName, kRate);
    fSpk->open(spkName, kRate, [this](float* out, uint32_t n) { fill(out, n); });
    fActive = true;
}

void SelfMeasure::setMicCal(const float* grid) { fEngine->setMicCal(grid); }
void SelfMeasure::setFit(const afx::roomfit::Fit& f) { fEngine->setFit(f); }

int   SelfMeasure::status() const   { return fEngine->status; }
float SelfMeasure::progress() const { return fEngine->progress; }
float SelfMeasure::micLevel() const { return fEngine->micLevelDb; }
int   SelfMeasure::micStatus() const { return fMic->status(); }
int   SelfMeasure::speakerStatus() const { return fSpk->status(); }

void SelfMeasure::fill(float* out, uint32_t frames)
{
    afx::RoomEqEngine& e = *fEngine;

    // mirror the host's settings and EQ bands (measure/test-noise come only from requests below)
    if (fHost) {
        for (uint32_t i = 0; i < (uint32_t)kRoomParamCount; ++i)
            if (fMirror[i] && e.params[i] != fHost[i]) e.setParam(i, fHost[i]);
    }

    const uint32_t req = fMeasureReq.load();
    if (req != fLastReq) {
        fLastReq = req;
        const uint32_t which = fVerifyReq.load() ? rVerify : rMeasure;
        e.setParam(rMeasure, 0.f); e.setParam(rVerify, 0.f);   // fresh 0 -> 1 edge starts a measurement
        e.setParam(which, 1.f);
    }
    if (fCancelReq.exchange(false)) { e.setParam(rMeasure, 0.f); e.setParam(rVerify, 0.f); }
    const float tn = fTestNoise.load() ? 1.f : 0.f;
    if (e.params[rTestNoise] != tn) e.setParam(rTestNoise, tn);

    uint32_t done = 0;
    while (done < frames) {
        const uint32_t n = std::min(kChunk, frames - done);
        fMic->read(fMicBuf.data(), n);
        // no music here: only the test noise (through the EQ) or the raw measurement noise
        e.process(fZero.data(), fZero.data(), fMicBuf.data(), nullptr, fL.data(), fR.data(), n);
        for (uint32_t i = 0; i < n; ++i) { out[2 * (done + i)] = fL[i]; out[2 * (done + i) + 1] = fR[i]; }
        done += n;
    }
}
