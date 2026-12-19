#!/usr/bin/make -f
# SI Tune - built with DPF

NAME = si_tune

FILES_DSP = PluginTune.cpp
FILES_UI  = UITune.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common
ifneq ($(WINDOWS),true)
ifneq ($(MACOS),true)
LINK_FLAGS += -lrt
endif
endif

TARGETS = vst3 clap vst2

# no Audio Unit: DPF's AU wrapper has no sidechain bus, and this plugin needs one (VST3/CLAP/VST2 on Mac)
ifeq ($(MACOS),true)
else ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
