// SI Limiter - plugin (shared SI effect wrapper)
#include "FxLoudness.hpp"
#define FX_ENGINE          afx::LimEngine
#define FX_LABEL           "SILimiter"
#define FX_DESCRIPTION     "A transparent true-peak brickwall limiter: nothing passes the ceiling, including the peaks between samples."
#define FX_WANT_TEMPO      0
#define FX_DYNAMIC_LATENCY 1
#include "FxPlugin.hpp"
