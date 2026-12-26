#!/usr/bin/make -f
# SI Flanger - built with DPF

NAME = si_flanger

FILES_DSP = PluginFlanger.cpp
FILES_UI  = UIFlanger.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

TARGETS = vst3 clap vst2

ifeq ($(MACOS),true)
TARGETS += au
else ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
