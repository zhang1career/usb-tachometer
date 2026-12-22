TARGET = usb_tachometer

# Adjust the XRAM location and size to leave space for the USB DMA buffers
# Buffer layout in XRAM:
# 0x0000 Ep0Buffer[8]
# 0x0040 Ep1Buffer[8]
# 0x0080 EP2Buffer[2*64]
#
# This takes a total of 256bytes, so there are 768 bytes left.
XRAM_SIZE = 0x0300
XRAM_LOC = 0x0100

C_FILES = \
	main.c \
	tach.c \
	wire.c \
	disp.c \
	../_upstream/include/debug.c

FREQ_SYS = 16000000
EXTRA_FLAGS = --stack-auto
pre-flash:

include ../_upstream/examples/Makefile.include

CC := $(abspath ../../tools/sdcc-4.6.0/bin/sdcc)
OBJCOPY := $(abspath ../../tools/sdcc-4.6.0/bin/sdobjcopy)
PACK_HEX := $(abspath ../../tools/sdcc-4.6.0/bin/packihx)