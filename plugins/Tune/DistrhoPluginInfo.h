#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND   "StreamingIdiot"
#define DISTRHO_PLUGIN_NAME    "SI Tune"
#define DISTRHO_PLUGIN_URI     "https://streamingidiot.com/plugins/tune"
#define DISTRHO_PLUGIN_CLAP_ID "com.streamingidiot.tune"

#define DISTRHO_PLUGIN_BRAND_ID  StId
#define DISTRHO_PLUGIN_UNIQUE_ID STun

#define DISTRHO_PLUGIN_HAS_UI          1
#define DISTRHO_PLUGIN_IS_RT_SAFE      1
#define DISTRHO_PLUGIN_WANT_LATENCY    1
#define DISTRHO_PLUGIN_WANT_MIDI_INPUT 1
#define DISTRHO_PLUGIN_NUM_INPUTS      4   // 1-2 vocal, 3-4 music track (sidechain) for its chords
#define DISTRHO_PLUGIN_NUM_OUTPUTS     2
#define DISTRHO_UI_USE_NANOVG          1
#define DISTRHO_UI_USER_RESIZABLE      0
#define DISTRHO_UI_DEFAULT_WIDTH       960
#define DISTRHO_UI_DEFAULT_HEIGHT      580
#define DISTRHO_PLUGIN_VST3_CATEGORIES "Fx|Pitch Shift"
#define DISTRHO_PLUGIN_CLAP_FEATURES   "audio-effect", "pitch-correction", "stereo"

#endif
