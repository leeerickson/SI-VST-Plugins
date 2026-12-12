// Audio Fixer as an app module (see SiModule.hpp)
#include "AudioFixerDSP.hpp"
#include "SiModule.hpp"

static afx::AudioFixerEngine engine;

const char* moduleId() { return "si.audiofixer"; }
const char* moduleName() { return "Audio Fixer"; }
uint32_t paramCount() { return kParamCount; }
ParamDesc paramDesc(uint32_t i) {
    const ParamInfo p = getParamInfo(i);
    return { p.name, p.symbol, p.unit, p.min, p.max, p.def,
             (p.log ? kSiLog : 0u) | (p.toggle ? kSiToggle : 0u) | (p.output ? kSiOutput : 0u) | (isIntegerParam(i) ? kSiInteger : 0u) };
}
float meterValue(uint32_t i, bool& isMeter) {
    isMeter = true;
    switch (i) {
    case pGR1: case pGR2: case pGR3: case pGR4: return engine.meterGR[i - pGR1];
    case pInLevel:  return engine.meterIn;
    case pOutLevel: return engine.meterOut;
    case pBandLvl1: case pBandLvl2: case pBandLvl3: case pBandLvl4: return engine.meterBand[i - pBandLvl1];
    case pGateGR:    return engine.meterGateGR;
    case pDeessGR:   return engine.meterDeessGR;
    case pRiderGain: return engine.meterRider;
    case pLoudness:  return engine.meterLufs;
    }
    isMeter = false;
    return 0.f;
}
void engineSetRate(double fs) { engine.setSampleRate(fs); }
void engineSet(uint32_t i, float v) { engine.setParam(i, v); }
void engineReset() { engine.reset(); }
void engineProcess(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) { engine.process(inL, inR, outL, outR, n); }
