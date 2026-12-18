CROSS  = arm-none-eabi-
CC     = $(CROSS)gcc
OBJCOPY= $(CROSS)objcopy
SIZE   = $(CROSS)size

CPU    = -mcpu=cortex-m7 -mthumb -mfloat-abi=soft
CFLAGS = $(CPU) -Wall -Wextra -O2 -ffreestanding -fno-common -nostdlib
LDFLAGS= $(CPU) -nostdlib -Wl,--gc-sections -T ram.ld

SRC = src/startup.c src/main.c
OBJ = $(SRC:.c=.o)

all: flasher.elf flasher.bin
	$(SIZE) flasher.elf

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

flasher.elf: $(OBJ) ram.ld
	$(CC) $(LDFLAGS) $(OBJ) -o $@

flasher.bin: flasher.elf
	$(OBJCOPY) -O binary $< $@

clean:
	rm -f $(OBJ) flasher.elf flasher.bin

.PHONY: all clean
