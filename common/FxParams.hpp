// Shared parameter description for the SI effect plugins (Chorus, Flanger, Delay, Reverb,
// Compressor, EQ). Each engine provides a table of these plus optional names for list params.
#pragma once
#include <cstdint>

enum FxFlags : uint32_t { fxLog = 1, fxOut = 2, fxInt = 4, fxBool = 8 };

struct FxParam {
    const char* name; const char* symbol; const char* unit;
    float min, max, def;
    uint32_t flags;
    const char* const* names;   // list params: one name per integer value (else nullptr)
    int nameCount;
};
