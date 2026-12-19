#!/usr/bin/make -f
# RoomEQ - built with DPF

NAME = si_roomeq

FILES_DSP = PluginRoomEQ.cpp MicCaptureImpl.cpp SelfMeasureImpl.cpp
FILES_UI  = UIRoomEQ.cpp

include ../../dpf/Makefile.plugins.mk

BUILD_CXX_FLAGS += -I../../common

# single-binary formats only (the UI lists capture devices through the plugin's MicCapture code)
TARGETS = vst3 clap vst2

# no Audio Unit on Mac: DPF's AU wrapper has no sidechain bus (Room EQ's inputs 3-4); VST3/CLAP/VST2 only
ifeq ($(MACOS),true)
LINK_FLAGS += -framework CoreAudio -framework AudioToolbox -framework CoreFoundation
endif

ifneq ($(WINDOWS),true)
LINK_FLAGS += -lpthread -ldl
endif

all: $(TARGETS)
