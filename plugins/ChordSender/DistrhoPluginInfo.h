#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND   "StreamingIdiot"
#define DISTRHO_PLUGIN_NAME    "SI Chord Sender"
#define DISTRHO_PLUGIN_URI     "https://streamingidiot.com/plugins/chord-sender"
#define DISTRHO_PLUGIN_CLAP_ID "com.streamingidiot.chord-sender"

#define DISTRHO_PLUGIN_BRAND_ID  StId
#define DISTRHO_PLUGIN_UNIQUE_ID SCSd

#define DISTRHO_PLUGIN_HAS_UI          1
#define DISTRHO_PLUGIN_IS_RT_SAFE      1
#define DISTRHO_PLUGIN_WANT_LATENCY    0
#define DISTRHO_PLUGIN_NUM_INPUTS      2
#define DISTRHO_PLUGIN_NUM_OUTPUTS     2
#define DISTRHO_UI_USE_NANOVG          1
#define DISTRHO_UI_USER_RESIZABLE      0
#define DISTRHO_UI_DEFAULT_WIDTH       640
#define DISTRHO_UI_DEFAULT_HEIGHT      380
#define DISTRHO_PLUGIN_VST3_CATEGORIES "Fx|Analyzer"
#define DISTRHO_PLUGIN_CLAP_FEATURES   "audio-effect", "analyzer", "utility", "stereo"

#endif
