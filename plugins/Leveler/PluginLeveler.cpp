// SI Leveler - plugin (shared SI effect wrapper)
#include "FxLoudness.hpp"
#define FX_ENGINE          afx::LevEngine
#define FX_LABEL           "SILeveler"
#define FX_DESCRIPTION     "Brings every song or clip to the same loudness (LUFS), slowly and musically, with true-peak protection."
#define FX_WANT_TEMPO      0
#define FX_DYNAMIC_LATENCY 1
#include "FxPlugin.hpp"
