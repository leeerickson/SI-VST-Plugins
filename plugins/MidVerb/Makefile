#!/usr/bin/make -f
# MidVerb - built with DPF

NAME = si_midverb

FILES_DSP = PluginMidVerb.cpp
FILES_UI  = UIMidVerb.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

TARGETS = vst3 clap vst2

ifeq ($(MACOS),true)
TARGETS += au
else ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
