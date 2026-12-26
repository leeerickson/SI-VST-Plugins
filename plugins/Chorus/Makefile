#!/usr/bin/make -f
# SI Chorus - built with DPF

NAME = si_chorus

FILES_DSP = PluginChorus.cpp
FILES_UI  = UIChorus.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

TARGETS = vst3 clap vst2

ifeq ($(MACOS),true)
TARGETS += au
else ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
