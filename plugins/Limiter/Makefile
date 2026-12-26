#!/usr/bin/make -f
# SI Limiter - built with DPF

NAME = si_limiter

FILES_DSP = PluginLimiter.cpp
FILES_UI  = UILimiter.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

TARGETS = vst3 clap vst2

ifeq ($(MACOS),true)
TARGETS += au
else ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
