// SI Delay - plugin (shared SI effect wrapper)
#include "FxModDelay.hpp"
#define FX_ENGINE      afx::DelayEngine
#define FX_LABEL       "SIDelay"
#define FX_DESCRIPTION "A full-range stereo delay with tempo sync, ping-pong, tape drive and ducking."
#define FX_WANT_TEMPO  1
#include "FxPlugin.hpp"
