#!/usr/bin/make -f
# SI Chord Sender - built with DPF

NAME = si_chord_sender

FILES_DSP = PluginChordSender.cpp
FILES_UI  = UIChordSender.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common
ifneq ($(WINDOWS),true)
ifneq ($(MACOS),true)
LINK_FLAGS += -lrt
endif
endif

TARGETS = vst3 clap vst2

ifeq ($(MACOS),true)
TARGETS += au
else ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
