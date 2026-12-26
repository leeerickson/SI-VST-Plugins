#!/usr/bin/make -f
# AudioFixer - built with DPF

NAME = si_audiofixer

FILES_DSP = PluginAudioFixer.cpp
FILES_UI  = UIAudioFixer.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

TARGETS = vst3 clap vst2

ifeq ($(MACOS),true)
TARGETS += au
else ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
