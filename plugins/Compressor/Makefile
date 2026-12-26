#!/usr/bin/make -f
# SI Compressor - built with DPF

NAME = si_compressor

FILES_DSP = PluginCompressor.cpp
FILES_UI  = UICompressor.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

TARGETS = vst3 clap vst2

ifeq ($(MACOS),true)
TARGETS += au
else ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
