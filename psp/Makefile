TARGET = ffbepsp
OBJS = src/main.o src/fbu.o src/anim.o src/render.o

INCDIR = src
CFLAGS = -O2 -G0 -Wall -std=gnu99
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
LDFLAGS =
LIBS = -lpspgu -lz -lm

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = FFBE PSP - Visor de unidades

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
