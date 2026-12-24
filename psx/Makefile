TARGET = psx-port
TYPE = ps-exe

SRCS = main.cpp ../build/card.cpp ../build/lz4.c

# PSYQo lives in the psxdev checkout; override with `make NUGGET=...`.
NUGGET ?= $(HOME)/projects/psxdev/third_party/nugget
RESOURCES ?= ../balatro-src/resources
# Look switch: `make CRT=0` for flat art and UI, without the CRT TV treatment (colour boost, dither, panel shading,
# text shadows); CRT=1, the default, with it. Each keeps its own generated art, so switching back is quick.
CRT ?= 1
ART = ../build/crt$(CRT)
GEN = $(ART)/assets.h ../build/setup.h ../build/texts.h $(ART)/art.h $(ART)/skins.h ../build/sounds.h ../build/layout.h ../build/tables.h ../build/colours.h ../build/rng.h

CPPFLAGS += -I$(ART) -I../build -DCRT=$(CRT)
# Development switch: `make TUTORIAL=1` for a build that plays the first-run tutorial; off by default, as each new build
# would start it again (a save is read only by the build that wrote it). The flag file rebuilds main.o when it changes.
TUTORIAL ?= 0
CPPFLAGS += -DTUTORIAL=$(TUTORIAL)
$(shell mkdir -p ../build; echo $(TUTORIAL) $(CRT) | cmp -s - ../build/tutorial.flag || echo $(TUTORIAL) $(CRT) > ../build/tutorial.flag)
CXXFLAGS = -std=c++20
# The PS1 has no FPU: luarng.h's doubles (the game's seeded shuffle, bit-exact) go through
# libgcc's software floating point.
CXXFLAGS += -msoft-float
LIBRARIES += $(shell $(PREFIX)-gcc -msoft-float -EL -print-libgcc-file-name 2>/dev/null || mipsel-none-elf-gcc -msoft-float -EL -print-libgcc-file-name)

# Our copy of psyqo's ps-exe.ld: the CD's 2 KB padding no longer takes RAM before .sbss (ps-exe.ld's header).
LDSCRIPT = ps-exe.ld
EXTRA_DEPS += ps-exe.ld
include $(NUGGET)/psyqo/psyqo.mk

main.o main.dep: $(GEN) ../build/tutorial.flag

../build/card.cpp: $(NUGGET)/psyqo/src/memory-card.cpp ../tools/card_driver.py
	python3 ../tools/card_driver.py $< $@

# nugget's LZ4 decoder, for the pages (copied, so its object lands here and not in the psxdev checkout).
../build/lz4.c: $(NUGGET)/lz4/lz4.c
	cp $< $@

../build/setup.h: ../tools/lua2psx.py ../tools/colours.py $(RESOURCES)/../globals.lua $(RESOURCES)/../game.lua $(RESOURCES)/../localization/en-us.lua $(RESOURCES)/../back.lua $(RESOURCES)/../functions/misc_functions.lua
	@mkdir -p ../build
	python3 ../tools/lua2psx.py $(RESOURCES)/.. $@

$(ART)/assets.h: ../tools/png2psx.py ../tools/glsl.py ../tools/colours.py $(wildcard $(RESOURCES)/shaders/*.fs) $(RESOURCES)/../functions/button_callbacks.lua $(RESOURCES)/../game.lua $(RESOURCES)/../globals.lua ../tools/lz4pack.py ../tools/crtcolour.py ../tools/tinyfont.py ../tools/bigfont.py ../tools/cardpreview.py $(wildcard $(RESOURCES)/textures/1x/*.png) $(RESOURCES)/../version.jkr
	@mkdir -p ../build
	@mkdir -p $(ART)
	CRT=$(CRT) python3 ../tools/png2psx.py $(RESOURCES) $@

# The art of Jokers, consumables, Vouchers, packs and Tags, half size, 16 colours each.
$(ART)/art.h: ../tools/art.py ../tools/crtcolour.py ../tools/png2psx.py ../tools/cardpreview.py $(RESOURCES)/../game.lua $(wildcard $(RESOURCES)/textures/1x/*.png)
	@mkdir -p ../build
	@mkdir -p $(ART)
	CRT=$(CRT) python3 ../tools/art.py $(RESOURCES) $@

# The face cards of Customize Deck (docs/customize-deck.md): skins.bin, for the disc, lands beside this header.
$(ART)/skins.h: ../tools/skins.py ../tools/lz4pack.py ../tools/crtcolour.py ../tools/png2psx.py ../tools/cardpreview.py $(RESOURCES)/../globals.lua $(RESOURCES)/../localization/en-us.lua $(wildcard $(RESOURCES)/textures/1x/collabs/*.png)
	@mkdir -p $(ART)
	CRT=$(CRT) python3 ../tools/skins.py $(RESOURCES) $(ART)

# The seeded hash's constants.
../build/rng.h: ../tools/rng.py $(shell find $(RESOURCES)/.. -name '*.lua' -not -path '*/localization/*')
	@mkdir -p ../build
	python3 ../tools/rng.py $(RESOURCES)/.. $@

# The game's palette (self.C in globals.lua).
../build/colours.h: ../tools/colours.py ../tools/texts.py $(RESOURCES)/../globals.lua $(RESOURCES)/../functions/misc_functions.lua $(RESOURCES)/../functions/common_events.lua $(RESOURCES)/../game.lua $(wildcard $(RESOURCES)/shaders/*.fs)
	@mkdir -p ../build
	python3 ../tools/colours.py $(RESOURCES)/.. $@

# The item ids and the numbers the rules use, from the game's tables.
../build/tables.h: ../tools/tables.py ../tools/lua2psx.py $(RESOURCES)/../game.lua $(RESOURCES)/../functions/common_events.lua $(RESOURCES)/../functions/misc_functions.lua $(RESOURCES)/../globals.lua
	@mkdir -p ../build
	python3 ../tools/tables.py $(RESOURCES)/.. $@

# Runs the game's own Lua in PCSX-Redux for the numbers in the card texts.
../build/texts.h: ../tools/texts.py ../tools/colours.py ../tools/texts.lua ../tools/original.lua ../tools/lua2psx.py ../tools/credits.py ../tools/bigfont.py $(RESOURCES)/../functions/UI_definitions.lua $(RESOURCES)/../functions/misc_functions.lua $(RESOURCES)/../game.lua $(RESOURCES)/../localization/en-us.lua $(RESOURCES)/../challenges.lua
	@mkdir -p ../build
	python3 ../tools/texts.py $@

# The game's sounds as PS1 audio (docs/sound.md): the effects bank and the music land in ../build/sound beside this header.
../build/sounds.h: ../tools/sound.py ../tools/sound.lua $(wildcard $(RESOURCES)/sounds/*.ogg) $(addprefix $(RESOURCES)/../,game.lua card.lua engine/sound_manager.lua functions/misc_functions.lua functions/common_events.lua functions/UI_definitions.lua)
	@mkdir -p ../build
	python3 ../tools/sound.py $(RESOURCES) $@

# The disc: the game, the effects, the face cards and the music. The .ps-exe alone runs too, without music or collab faces.
all: ../build/psx-port.bin
../build/psx-port.bin: $(TARGET).ps-exe ../build/sounds.h $(ART)/skins.h
	python3 ../tools/sound.py disc $< $@ $(ART)/skins.bin

.PHONY: run run-headless play test
# The saved run's layout: a save loads in any build whose kLayout is the same (tools/layout.py).
../build/layout.h: ../tools/layout.py $(wildcard *.h) ../build/tables.h ../build/setup.h ../build/texts.h ../build/sounds.h $(ART)/art.h $(ART)/skins.h $(ART)/assets.h
	python3 ../tools/layout.py c++ . $@ ../build $(ART)

test: ../build/rng.h ../build/tables.h ../build/setup.h ../build/texts.h ../build/sounds.h ../build/layout.h
	python3 ../tools/crtcolour.py && python3 ../tools/crtshot.py
	python3 ../tools/glsl.py
	python3 ../tools/sound.py check
	@mkdir -p ../build
	c++ -std=c++20 -Wall -o ../build/seedcode_test tests/seedcode_test.cpp && ../build/seedcode_test
	@# no fused multiply-add: the PS1 and the PC game round after each step
	c++ -std=c++20 -Wall -ffp-contract=off -I../build -o ../build/run_test tests/run_test.cpp && ../build/run_test
	c++ -std=c++20 -Wall -ffp-contract=off -I../build -o ../build/shop_test tests/shop_test.cpp && ../build/shop_test
	c++ -std=c++20 -Wall -I../build -o ../build/profile_test tests/profile_test.cpp && ../build/profile_test

run: all
	../tools/run.sh

play:  # no dependencies: the last finished, checked pair in build/play, never a half-done build
	GAME=$(abspath ../build/play) ../tools/run.sh

run-headless: all
	../tools/run.sh --headless

clean::
	rm -f $(GEN)
