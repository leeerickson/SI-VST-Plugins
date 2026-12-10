#!/usr/bin/make -f
# SI Harmony - built with DPF

NAME = si_harmony

FILES_DSP = PluginHarmony.cpp
FILES_UI  = UIHarmony.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

TARGETS = vst3 clap vst2

ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
