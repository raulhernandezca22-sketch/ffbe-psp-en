TARGET = ffbemaps
OBJS = main.o ../src/quests.o ../src/field.o ../src/fieldmap.o ../src/fieldvm.o ../src/mapfx.o ../src/se.o ../src/render.o ../src/fbu.o ../src/anim.o

INCDIR = ../src
CFLAGS = -O2 -G0 -Wall -std=gnu99 $(EXTRA_CFLAGS)
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBS = -lpspgu -lz -lpsprtc -lpspaudio -lm

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = FFBE PSP - Mapas
PSP_LARGE_MEMORY = 1

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
