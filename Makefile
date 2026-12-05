# SPDX-License-Identifier: GPL-3.0-only
DEVKITPRO ?= /opt/devkitpro
DEVKITARM ?= $(DEVKITPRO)/devkitARM
PYTHON ?= python3
MAKEROM ?= makerom
BANNERTOOL ?= bannertool
export PATH := $(DEVKITARM)/bin:$(DEVKITPRO)/tools/bin:$(PATH)

TARGET := SMKSYNTH-Pocket-Studio-C4.2-MIDI-R4
BUILD := build
GEN := generated
TOOLS := $(DEVKITPRO)/tools/bin
CTRULIB := $(DEVKITPRO)/libctru
ARM := $(DEVKITARM)/bin/arm-none-eabi-
ARCH := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
COMMON := $(ARCH) -std=gnu11 -O2 -fno-strict-aliasing -mword-relocations -ffunction-sections -fdata-sections
INCLUDES := -I$(CTRULIB)/include -I$(GEN) -I$(GEN)/firmware/gen -I$(GEN)/firmware/src -I$(BUILD)
OBJECTS := $(addprefix $(BUILD)/, main.o rtp_midi.o wifi_midi.o dsp.o song.o player.o scope.o ui.o wordmark.o interface-font.o)

.PHONY: all cia clean host-test c3-test rtp-test
all: $(TARGET).3dsx
cia: $(TARGET).cia

$(GEN)/.stamp: tools/prepare.py assets/logo.png assets/favorites-pfv2.bin $(wildcard upstream/firmware/src/* upstream/firmware/gen/*)
	$(PYTHON) tools/prepare.py
	touch $@

$(BUILD):
	mkdir -p $@

$(BUILD)/wordmark.t3x: $(GEN)/.stamp | $(BUILD)
	printf '%s\n' '--atlas --format=rgba8888 ../generated/wordmark.png' > $(BUILD)/wordmark.t3s
	$(TOOLS)/tex3ds -i $(BUILD)/wordmark.t3s -o $@

$(BUILD)/wordmark_t3x.h: $(BUILD)/wordmark.t3x
	printf '%s\n' 'extern const unsigned char wordmark_t3x[];' '#define wordmark_t3x_size $(shell wc -c < $(BUILD)/wordmark.t3x)' > $@

$(BUILD)/wordmark.o: $(BUILD)/wordmark.t3x
	{ $(TOOLS)/bin2s $<; printf '\n'; } | $(ARM)as -o $@

$(BUILD)/interface-font.bcfnt: assets/DejaVuSans.ttf | $(BUILD)
	$(PYTHON) -c "print(' '.join(str(i) for i in list(range(32,127))+list(range(160,256))))" > $(BUILD)/ascii.txt
	$(TOOLS)/mkbcfnt -s 13 -w $(BUILD)/ascii.txt -o $@ $<

$(BUILD)/interface-font.o: $(BUILD)/interface-font.bcfnt
	{ $(TOOLS)/bin2s $<; printf '\n'; } | $(ARM)as -o $@

$(BUILD)/interface_font_bcfnt.h: $(BUILD)/interface-font.bcfnt
	printf '%s\n' 'extern const unsigned char interface_font_bcfnt[];' '#define interface_font_bcfnt_size $(shell wc -c < $(BUILD)/interface-font.bcfnt)' > $@

$(BUILD)/main.o: $(BUILD)/wordmark_t3x.h $(BUILD)/interface_font_bcfnt.h
$(BUILD)/%.o: source/%.c $(GEN)/.stamp | $(BUILD)
	$(ARM)gcc $(COMMON) $(INCLUDES) -MMD -MP -c $< -o $@

$(TARGET).elf: $(OBJECTS)
	$(ARM)gcc $(ARCH) -specs=3dsx.specs -Wl,--gc-sections -L$(CTRULIB)/lib -o $@ $(OBJECTS) -lcitro2d -lcitro3d -lctru -lm

$(TARGET).smdh: $(GEN)/.stamp
	$(TOOLS)/smdhtool --create "SMKSYNTH Pocket Studio" "Portable synthesizer and sequencer | MIDI R4" "Marcus Padrini" $(GEN)/icon-48.png $@ $(GEN)/icon-24.png

$(TARGET).3dsx: $(TARGET).elf $(TARGET).smdh
	$(TOOLS)/3dsxtool $< $@ --smdh=$(TARGET).smdh

$(BUILD)/banner.bnr: $(GEN)/.stamp | $(BUILD)
	$(PYTHON) -c "import wave; f=wave.open('$(BUILD)/silent.wav','wb'); f.setparams((1,2,22050,2205,'NONE','not compressed')); f.writeframes(bytes(4410)); f.close()"
	$(BANNERTOOL) makebanner -i $(GEN)/banner.png -a $(BUILD)/silent.wav -o $@

$(TARGET).cia: $(TARGET).elf $(TARGET).smdh $(BUILD)/banner.bnr cia/app.rsf
	$(MAKEROM) -f cia -o $@ -rsf cia/app.rsf -target t -exefslogo -elf $(TARGET).elf -icon $(TARGET).smdh -banner $(BUILD)/banner.bnr

host-test: $(GEN)/.stamp | $(BUILD)
	$(CC) -std=gnu11 -O2 -fno-strict-aliasing $(INCLUDES) -Isource tests/host_test.c source/dsp.c source/song.c source/player.c source/scope.c -lm -o $(BUILD)/host-test
	$(BUILD)/host-test

c3-test: $(GEN)/.stamp | $(BUILD)
	$(CC) -std=gnu11 -O2 -fno-strict-aliasing $(INCLUDES) -Isource tests/c3_test.c source/dsp.c source/song.c source/player.c source/scope.c source/ui.c -lm -o $(BUILD)/c3-test
	$(BUILD)/c3-test $(C2_FIXTURE)

SMK_RTP_SOURCE ?= tools
rtp-test: | $(BUILD)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -Isource -I$(SMK_RTP_SOURCE) tests/rtp_interop_test.c source/rtp_midi.c -o $(BUILD)/rtp-test
	$(BUILD)/rtp-test

clean:
	rm -rf $(BUILD) $(GEN) $(TARGET).elf $(TARGET).smdh $(TARGET).3dsx $(TARGET).cia

-include $(OBJECTS:.o=.d)
