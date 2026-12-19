#!/usr/bin/make -f
# RoomEQ - built with DPF

NAME = si_roomeq

FILES_DSP = PluginRoomEQ.cpp MicCaptureImpl.cpp SelfMeasureImpl.cpp
FILES_UI  = UIRoomEQ.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

# single-binary formats only (the UI lists capture devices through the plugin's MicCapture code)
TARGETS = vst3 clap vst2

ifeq ($(MACOS),true)
TARGETS += au
LINK_FLAGS += -framework CoreAudio -framework AudioToolbox -framework CoreFoundation
endif

ifneq ($(WINDOWS),true)
LINK_FLAGS += -lpthread -ldl
endif

all: $(TARGETS)
