#!/usr/bin/make -f
# SI Talkover - built with DPF

NAME = si_talkover

FILES_DSP = PluginTalkover.cpp
FILES_UI  = UITalkover.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

TARGETS = vst3 clap vst2

ifeq ($(MACOS),true)
TARGETS += au
else ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
