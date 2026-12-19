ifeq ($(strip $(DEVKITARM)),)
$(error Define DEVKITARM (instala devkitPro con devkitARM))
endif

DEVKITPRO ?= /opt/devkitpro
LIBNDS    := $(DEVKITPRO)/libnds
CALICO    := $(DEVKITPRO)/calico
CC        := $(DEVKITARM)/bin/arm-none-eabi-gcc
NDSTOOL   := $(DEVKITPRO)/tools/bin/ndstool

TARGET := reflujo
ARCH   := -marm -mthumb-interwork
CFLAGS := -g -Wall -O2 -march=armv5te -mtune=arm946e-s -fomit-frame-pointer \
          -ffast-math $(ARCH) -I$(LIBNDS)/include -I$(CALICO)/include -D__NDS__ -DARM9
LDFLAGS := -specs=ds_arm9.specs -g $(ARCH) -L$(LIBNDS)/lib -L$(CALICO)/lib

all: $(TARGET).nds

$(TARGET).nds: $(TARGET).elf
	$(NDSTOOL) -c $@ -9 $< -b $(LIBNDS)/icon.bmp "Reflujo;Novela visual;Demo"

$(TARGET).elf: main.c
	$(CC) $(CFLAGS) main.c -o $@ $(LDFLAGS) -Wl,--start-group -lnds9 -lcalico_ds9 -Wl,--end-group

clean:
	rm -f $(TARGET).elf $(TARGET).nds

.PHONY: all clean
