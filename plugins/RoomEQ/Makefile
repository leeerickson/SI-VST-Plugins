#!/usr/bin/make -f
# RoomEQ - built with DPF

NAME = si_roomeq

FILES_DSP = PluginRoomEQ.cpp
FILES_UI  = UIRoomEQ.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

TARGETS = vst3 clap

ifneq ($(WINDOWS),true)
TARGETS += lv2_sep
endif

all: $(TARGETS)
