#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND   "StreamingIdiot"
#define DISTRHO_PLUGIN_NAME    "Upmixer"
#define DISTRHO_PLUGIN_URI     "https://streamingidiot.com/plugins/upmixer"
#define DISTRHO_PLUGIN_CLAP_ID "com.streamingidiot.upmixer"

#define DISTRHO_PLUGIN_BRAND_ID  StId
#define DISTRHO_PLUGIN_UNIQUE_ID UpMx

#define DISTRHO_PLUGIN_HAS_UI        1
#define DISTRHO_PLUGIN_IS_RT_SAFE    1
#define DISTRHO_PLUGIN_WANT_LATENCY  1
// 5.1 in and out, channel order L R C LFE Ls Rs (see patches/dpf-vst3-6ch-is-5.1.patch)
#define DISTRHO_PLUGIN_NUM_INPUTS    6
#define DISTRHO_PLUGIN_NUM_OUTPUTS   6
#define DISTRHO_UI_USE_NANOVG        1
#define DISTRHO_UI_USER_RESIZABLE    0
#define DISTRHO_UI_DEFAULT_WIDTH     960
#define DISTRHO_UI_DEFAULT_HEIGHT    640
#define DISTRHO_PLUGIN_VST3_CATEGORIES "Fx|Spatial|Surround"
#define DISTRHO_PLUGIN_CLAP_FEATURES   "audio-effect", "surround", "reverb"

#endif
