#!/usr/bin/make -f
# Voice Studio - built with DPF

NAME = si_voicestudio

FILES_DSP = PluginVoiceStudio.cpp \
	rn_denoise.c rn_rnn.c rn_rnn_data.c rn_pitch.c rn_kiss_fft.c rn_celt_lpc.c
FILES_UI  = UIVoiceStudio.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common -I../../thirdparty/rnnoise/include
BUILD_C_FLAGS   += -I../../thirdparty/rnnoise/include -I../../thirdparty/rnnoise/src -DFLOAT_APPROX -w

TARGETS = vst3 clap vst2

ifeq ($(MACOS),true)
TARGETS += au
else ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
