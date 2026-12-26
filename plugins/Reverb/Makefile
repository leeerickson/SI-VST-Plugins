#!/usr/bin/make -f
# SI Reverb - built with DPF

NAME = si_reverb

FILES_DSP = PluginReverb.cpp
FILES_UI  = UIReverb.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

TARGETS = vst3 clap vst2

ifeq ($(MACOS),true)
TARGETS += au
else ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
