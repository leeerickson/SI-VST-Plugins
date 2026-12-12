// SI Meter - plugin (shared SI effect wrapper)
#include "FxMeter.hpp"
#define FX_ENGINE          afx::MeterEngine
#define FX_LABEL           "SIMeter"
#define FX_DESCRIPTION     "Loudness meter for delivery: integrated LUFS, loudness range, true peak and a pass or fail against streaming and broadcast targets."
#define FX_WANT_TRANSPORT  1
#include "FxPlugin.hpp"
