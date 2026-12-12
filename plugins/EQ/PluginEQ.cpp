// SI EQ - plugin (shared SI effect wrapper)
#include "FxSpaceDyn.hpp"
#define FX_ENGINE      afx::EqEngine
#define FX_LABEL       "SIEQ"
#define FX_DESCRIPTION "A seven-band equaliser: cuts, shelves and three bells that can move with the music, drawn as a curve you can drag over a live spectrum."
#define FX_BUS_KEY     1
#define FX_WANT_TEMPO  0
#include "FxPlugin.hpp"
