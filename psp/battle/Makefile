TARGET = ffbebattle
OBJS = ../src/field.o ../src/fieldmap.o ../src/fieldvm.o ../src/battle_main.o ../src/fbu.o ../src/anim.o ../src/render.o ../src/assets.o ../src/battledata.o ../src/missions.o ../src/roster.o ../src/items.o ../src/ai.o ../src/espers.o ../src/scripts.o ../src/passives.o ../src/fields.o ../src/story.o ../src/gates.o ../src/quests.o ../src/recipes.o ../src/modes.o ../src/morale.o ../src/movie.o ../src/challenges.o ../src/spchal.o ../src/rmmap.o ../src/areamap.o ../src/ui.o ../src/icons.o ../src/bgm.o ../src/mapfx.o ../src/bmfont.o ../src/se.o ../src/battlefx.o ../src/keyitems.o ../src/gacha.o ../src/unitup.o ../src/expedition.o ../src/vcards.o ../src/exchange.o ../src/ffpath.o ../src/mail.o ../src/box.o ../src/tfa.o ../src/library.o ../src/tutorials.o

INCDIR = ../src
# ffpath.h en todos los .c: rutas del EBOOT o del ISO (ver ffpath.h)
CFLAGS = -O2 -G0 -Wall -std=gnu99 -include ../src/ffpath.h $(EXTRA_CFLAGS)
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBS = -lpspgum -lpspgu -lz -lpsprtc -lpspmp3 -lpspaudio -lpsputility -lpspjpeg -lpsppower -lm

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = FFBE PSP
# las imágenes del menú de la PSP (tools/build_xmb_images.py, del arte de portada de la galería del juego)
PSP_EBOOT_ICON = ICON0.PNG
PSP_EBOOT_PIC0 = PIC0.PNG
PSP_EBOOT_PIC1 = PIC1.PNG
# MEMSIZE=1: los 52 MB de la PSP-2000/3000 (PPSSPP lo respeta)
PSP_LARGE_MEMORY = 1

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
