#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND   "StreamingIdiot"
#define DISTRHO_PLUGIN_NAME    "SI Flanger"
#define DISTRHO_PLUGIN_URI     "https://streamingidiot.com/plugins/flanger"
#define DISTRHO_PLUGIN_CLAP_ID "com.streamingidiot.flanger"

#define DISTRHO_PLUGIN_BRAND_ID  StId
#define DISTRHO_PLUGIN_UNIQUE_ID SFlg

#define DISTRHO_PLUGIN_HAS_UI        1
#define DISTRHO_PLUGIN_IS_RT_SAFE    1
#define DISTRHO_PLUGIN_WANT_LATENCY  1
#define DISTRHO_PLUGIN_WANT_TIMEPOS  0
#define DISTRHO_PLUGIN_NUM_INPUTS    2
#define DISTRHO_PLUGIN_NUM_OUTPUTS   2
#define DISTRHO_UI_USE_NANOVG        1
#define DISTRHO_UI_USER_RESIZABLE    0
#define DISTRHO_UI_DEFAULT_WIDTH     900
#define DISTRHO_UI_DEFAULT_HEIGHT    520
#define DISTRHO_PLUGIN_VST3_CATEGORIES "Fx|Modulation"
#define DISTRHO_PLUGIN_CLAP_FEATURES   "audio-effect", "flanger", "stereo"

#endif
