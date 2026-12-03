#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND   "StreamingIdiot"
#define DISTRHO_PLUGIN_NAME    "Room EQ"
#define DISTRHO_PLUGIN_URI     "https://streamingidiot.com/plugins/room-eq"
#define DISTRHO_PLUGIN_CLAP_ID "com.streamingidiot.roomeq"

#define DISTRHO_PLUGIN_BRAND_ID  StId
#define DISTRHO_PLUGIN_UNIQUE_ID RmEq

#define DISTRHO_PLUGIN_HAS_UI        1
#define DISTRHO_PLUGIN_IS_RT_SAFE    1
// 2 main inputs + 2 sidechain inputs (measurement mic)
#define DISTRHO_PLUGIN_NUM_INPUTS    4
#define DISTRHO_PLUGIN_NUM_OUTPUTS   2
#define DISTRHO_UI_USE_NANOVG        1
#define DISTRHO_PLUGIN_WANT_STATE    1
#define DISTRHO_UI_FILE_BROWSER      1
// UI talks to the plugin directly, so measuring works while the host is stopped
#define DISTRHO_PLUGIN_WANT_DIRECT_ACCESS 1
#define DISTRHO_UI_USER_RESIZABLE    0
#define DISTRHO_UI_DEFAULT_WIDTH     960
#define DISTRHO_UI_DEFAULT_HEIGHT    600
#define DISTRHO_PLUGIN_VST3_CATEGORIES "Fx|EQ|Analyzer"
#define DISTRHO_PLUGIN_CLAP_FEATURES   "audio-effect", "equalizer", "analyzer"

#endif
