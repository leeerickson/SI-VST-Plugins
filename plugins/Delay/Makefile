#!/usr/bin/make -f
# SI Delay - built with DPF

NAME = si_delay

FILES_DSP = PluginDelay.cpp
FILES_UI  = UIDelay.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

TARGETS = vst3 clap vst2

ifeq ($(MACOS),true)
TARGETS += au
else ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
