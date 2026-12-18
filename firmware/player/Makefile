CROSS   = arm-none-eabi-
CC      = $(CROSS)gcc
OBJCOPY = $(CROSS)objcopy
SIZE    = $(CROSS)size

# couche OST (dépôt cloné, lecture seule) + FatFS
OST  = ../../external/open-story-teller/software
FF   = $(OST)/system/ff
LIB  = $(OST)/library
VM   = $(OST)/chip32
INC  = -Isrc -I$(OST)/system -I$(FF) -I$(LIB) -I$(VM)

CPU     = -mcpu=cortex-m7 -mthumb -mfloat-abi=soft
CFLAGS  = $(CPU) -Wall -Wextra -O2 -ffreestanding -fno-common -nostdlib $(INC) -DMSC_WRITABLE
LDFLAGS = $(CPU) -nostdlib -Wl,--gc-sections -T qspi.ld

# sources locales + FatFS
LOCAL = startup ost_hal_lunii sdmmc2 diskio_sdmmc string_min usb main
FFSRC = ff ffsystem ff_stubs
LIBSRC= mini_qoi
VMSRC = chip32_vm
OBJ   = $(addprefix build/,$(addsuffix .o,$(LOCAL) $(FFSRC) $(LIBSRC) $(VMSRC)))

vpath %.c src $(FF) $(LIB) $(VM)

all: player.elf player.bin
	$(SIZE) player.elf

build/%.o: %.c | build
	$(CC) $(CFLAGS) -c $< -o $@

build:
	mkdir -p build

player.elf: $(OBJ) qspi.ld
	$(CC) $(LDFLAGS) $(OBJ) -lgcc -o $@

player.bin: player.elf
	$(OBJCOPY) -O binary $< $@

clean:
	rm -rf build player.elf player.bin

.PHONY: all clean
