// Mid Verb as an app module (see SiModule.hpp)
#include "MidVerbDSP.hpp"
#include "SiModule.hpp"

static afx::MidVerbEngine engine;

const char* moduleId() { return "si.midverb"; }
const char* moduleName() { return "Mid Verb"; }
uint32_t paramCount() { return kMidVerbParamCount; }
ParamDesc paramDesc(uint32_t i) {
    const MidVerbParamInfo p = getMidVerbParamInfo(i);
    return { p.name, p.symbol, p.unit, p.min, p.max, p.def, (p.log ? kSiLog : 0u) | (p.output ? kSiOutput : 0u) };
}
float meterValue(uint32_t i, bool& isMeter) {
    isMeter = (i == mvWetLevel);
    return isMeter ? engine.meterWet : 0.f;
}
void engineSetRate(double fs) { engine.setSampleRate(fs); }
void engineSet(uint32_t i, float v) { engine.setParam(i, v); }
void engineReset() { engine.reset(); }
void engineProcess(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) { engine.process(inL, inR, outL, outR, n); }
