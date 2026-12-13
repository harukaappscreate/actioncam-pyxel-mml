CC_HOST ?= clang
SDL2_PREFIX ?= $(shell brew --prefix sdl2 2>/dev/null || echo /opt/homebrew/opt/sdl2)
CFLAGS_HOST = -O2 -Wall -Wextra -Werror -std=c99
CFLAGS_SDL  = $(CFLAGS_HOST) -I$(SDL2_PREFIX)/include/SDL2
LDFLAGS_SDL = -L$(SDL2_PREFIX)/lib -Wl,-rpath,$(SDL2_PREFIX)/lib -lSDL2
LDFLAGS_USB = -framework IOKit -framework CoreFoundation

OR1K_DIR ?= $(abspath toolchain/or1kle)
OR1K_PREFIX ?= $(OR1K_DIR)/bin/or1kle-elf-
CC_OR1K = $(OR1K_PREFIX)gcc
OBJCOPY_OR1K = $(OR1K_PREFIX)objcopy
SIZE_OR1K = $(OR1K_PREFIX)size
NM_OR1K = $(OR1K_PREFIX)nm
CFLAGS_OR1K = -B$(OR1K_DIR)/or1k-elf/bin/ -O2 -fno-pic -mhard-div -mhard-mul -ffreestanding -nostdlib -Wall -Wextra -Werror -std=c99

CORE_SRCS = core/pyxel_mml.c core/ui_162x132.c

.PHONY: all host or1k test clean

all: host or1k

host: out/mac_test out/pocket_mml_usb out/dump_spi_ax32xx

or1k: out/cam_synth.bin

out/mac_test: host/mac_test.c $(CORE_SRCS) core/ui_162x132.h
	@mkdir -p out
	$(CC_HOST) $(CFLAGS_HOST) host/mac_test.c $(CORE_SRCS) -lm -o $@

out/pocket_mml_usb: host/pocket_mml_usb.c firmware/proto.h
	@mkdir -p out
	$(CC_HOST) $(CFLAGS_SDL) host/pocket_mml_usb.c $(LDFLAGS_SDL) $(LDFLAGS_USB) -o $@

out/dump_spi_ax32xx: host/dump_spi_ax32xx.c
	@mkdir -p out
	$(CC_HOST) $(CFLAGS_HOST) host/dump_spi_ax32xx.c $(LDFLAGS_USB) -o $@

out/cam_synth.elf: firmware/cam_synth.c firmware/proto.h firmware/ax3295b_d600d_hw.h firmware/link_synth.ld $(CORE_SRCS) core/ui_162x132.h
	@mkdir -p out
	$(CC_OR1K) $(CFLAGS_OR1K) -T firmware/link_synth.ld firmware/cam_synth.c $(CORE_SRCS) -lgcc -o $@

out/cam_synth.bin: out/cam_synth.elf
	$(OBJCOPY_OR1K) -O binary $< $@
	$(SIZE_OR1K) $<

test: host
	./out/mac_test

clean:
	rm -rf out
