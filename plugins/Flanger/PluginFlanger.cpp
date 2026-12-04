// SI Flanger - plugin (shared SI effect wrapper)
#include "FxModDelay.hpp"
#define FX_ENGINE      afx::FlangerEngine
#define FX_LABEL       "SIFlanger"
#define FX_DESCRIPTION "A classic flanger with feedback, stereo phase and through-zero mode."
#define FX_WANT_TEMPO  0
#define FX_DYNAMIC_LATENCY 1
#include "FxPlugin.hpp"
