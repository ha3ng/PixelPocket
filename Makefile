# Pixel Pocket — Game Boy / Game Boy Color player for Nintendo 3DS
# Build: make            (needs devkitARM + libctru + citro2d/citro3d)

DEVKITPRO ?= /opt/devkitpro
DEVKITARM ?= $(DEVKITPRO)/devkitARM
export PATH := $(DEVKITARM)/bin:$(DEVKITPRO)/tools/bin:$(PATH)

TARGET      := PixelPocket
APP_TITLE   := Pixel Pocket
APP_DESC    := Game Boy / Color player
APP_AUTHOR  := homebrew
VER_MAJOR   := 1
VER_MINOR   := 8
VER_MICRO   := 0
# makerom 0.19 keeps only the major part of -ver (major << 10) in the CIA's
# title version; the full version is shown in the app itself.
TITLE_VER   := $(shell echo $$(( $(VER_MAJOR) << 10 )))

CC  := $(DEVKITARM)/bin/arm-none-eabi-gcc
CXX := $(DEVKITARM)/bin/arm-none-eabi-g++

BUILD := build
CORE  := core/gambatte
GB    := $(CORE)/libgambatte
LRC   := $(GB)/libretro-common

ARCH     := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
DEFINES  := -D__3DS__ -D_3DS -DARM11 -D__LIBRETRO__ -DHAVE_STDINT_H -DHAVE_INTTYPES_H \
            -DCC_RESAMPLER_NO_HIGHPASS -DVIDEO_RGB565 -DNDEBUG \
            -DAPP_VERSION='"$(VER_MAJOR).$(VER_MINOR).$(VER_MICRO)"'
INCLUDES := -I$(DEVKITPRO)/libctru/include -Isource \
            -I$(GB)/src -I$(GB)/include -I$(CORE)/common -I$(CORE)/common/resample \
            -I$(GB)/libretro -I$(LRC)/include
OPT      := -O2 -fomit-frame-pointer -ffunction-sections -fdata-sections -mword-relocations

CFLAGS   := $(ARCH) $(OPT) $(DEFINES) $(INCLUDES) -Wall -Wno-unused-function $(APP_EXTRA)
# -O3 measured ~5% faster in Azahar but makes the code 80 KB bigger, which
# the Old 3DS's small CPU cache may not like; keep the proven -O2.
CORE_OPT ?= -O2
CORE_LTO ?=
CORE_EXTRA ?=
CORECFLAGS := $(ARCH) $(OPT) $(CORE_OPT) $(CORE_LTO) $(CORE_EXTRA) -ffast-math $(DEFINES) $(INCLUDES) -w
CXXFLAGS := $(CORECFLAGS) -fno-exceptions -fno-rtti -std=gnu++11
LDFLAGS  := -specs=3dsx.specs $(ARCH) $(if $(CORE_LTO),$(CORE_OPT) $(CORE_LTO)) -Wl,--gc-sections -L$(DEVKITPRO)/libctru/lib
LIBS     := -lcitro2d -lcitro3d -lctru -lm

APP_SRC := $(wildcard source/*.c)

CORE_C := $(GB)/libretro/gambatte_log.c $(GB)/libretro/blipper.c $(GB)/libretro/cc_resampler.c \
  $(LRC)/compat/compat_posix_string.c $(LRC)/compat/compat_snprintf.c \
  $(LRC)/compat/compat_strcasestr.c $(LRC)/compat/compat_strl.c $(LRC)/compat/fopen_utf8.c \
  $(LRC)/encodings/encoding_utf.c $(LRC)/file/file_path.c $(LRC)/file/file_path_io.c \
  $(LRC)/streams/file_stream.c $(LRC)/streams/file_stream_transforms.c \
  $(LRC)/string/stdstring.c $(LRC)/time/rtime.c $(LRC)/vfs/vfs_implementation.c

S := $(GB)/src
CORE_CXX := $(S)/bootloader.cpp $(S)/cpu.cpp $(S)/gambatte.cpp $(S)/initstate.cpp \
  $(S)/interrupter.cpp $(S)/interruptrequester.cpp $(S)/gambatte-memory.cpp $(S)/sound.cpp \
  $(S)/statesaver.cpp $(S)/tima.cpp $(S)/video.cpp $(S)/video_libretro.cpp \
  $(S)/mem/cartridge.cpp $(S)/mem/cartridge_libretro.cpp $(S)/mem/huc3.cpp \
  $(S)/mem/memptrs.cpp $(S)/mem/rtc.cpp \
  $(S)/sound/channel1.cpp $(S)/sound/channel2.cpp $(S)/sound/channel3.cpp $(S)/sound/channel4.cpp \
  $(S)/sound/duty_unit.cpp $(S)/sound/envelope_unit.cpp $(S)/sound/length_counter.cpp \
  $(S)/video/ly_counter.cpp $(S)/video/lyc_irq.cpp $(S)/video/next_m0_time.cpp \
  $(S)/video/ppu.cpp $(S)/video/sprite_mapper.cpp $(GB)/libretro/libretro.cpp

APP_OBJ  := $(patsubst %.c,$(BUILD)/%.o,$(APP_SRC))
CORE_OBJ := $(patsubst %.c,$(BUILD)/%.o,$(CORE_C)) $(patsubst %.cpp,$(BUILD)/%.o,$(CORE_CXX))

.PHONY: all clean core cia art
all: $(TARGET).3dsx
core: $(CORE_OBJ)

$(BUILD)/source/%.o: source/%.c
	@mkdir -p $(dir $@)
	@echo "  CC   $<"
	@$(CC) $(CFLAGS) -MMD -c $< -o $@

$(BUILD)/$(CORE)/%.o: $(CORE)/%.c
	@mkdir -p $(dir $@)
	@echo "  CC   $<"
	@$(CC) $(CORECFLAGS) -MMD -c $< -o $@

# Per-file override for experiments, e.g. make CPU_OPT=-O3
CPU_OPT ?=
$(BUILD)/$(CORE)/libgambatte/src/cpu.o: CXXFLAGS += $(CPU_OPT)

$(BUILD)/$(CORE)/%.o: $(CORE)/%.cpp
	@mkdir -p $(dir $@)
	@echo "  CXX  $<"
	@$(CXX) $(CXXFLAGS) -MMD -c $< -o $@

$(TARGET).elf: $(APP_OBJ) $(CORE_OBJ)
	@echo "  LINK $@"
	@$(CXX) $(LDFLAGS) $^ $(LIBS) -o $@

$(TARGET).smdh: icon.png
	@$(DEVKITPRO)/tools/bin/smdhtool --create "$(APP_TITLE)" "$(APP_DESC)" "$(APP_AUTHOR)" icon.png $@

$(TARGET).3dsx: $(TARGET).elf $(TARGET).smdh
	@$(DEVKITPRO)/tools/bin/3dsxtool $< $@ --smdh=$(TARGET).smdh
	@echo "  BUILT $@"

# ---- CIA (installable from FBI etc.) --------------------------------------
TOOLS      ?= ../tools
MAKEROM    ?= $(TOOLS)/makerom/makerom
BANNERTOOL ?= $(TOOLS)/bannertool/build/bannertool

cia: $(TARGET).cia

# Redraw icon.png + cia/banner.png (+ preview_art.png) from tools/make_art.py
art:
	@python3 tools/make_art.py icon.png cia/banner.png preview_art.png

$(BUILD)/banner.bnr: cia/banner.png cia/audio.wav
	@mkdir -p $(BUILD)
	@$(BANNERTOOL) makebanner -i cia/banner.png -a cia/audio.wav -o $@

$(BUILD)/icon.icn: icon.png
	@mkdir -p $(BUILD)
	@$(BANNERTOOL) makesmdh -s "$(APP_TITLE)" -l "$(APP_DESC)" -p "$(APP_AUTHOR)" -i icon.png -o $@

# Logo: the built-in Homebrew logo from app.rsf. Real hardware rejects a CIA
# with no logo or with a modified one ("SD card removed"), so keep this as is.
$(TARGET).cia: $(TARGET).elf cia/app.rsf $(BUILD)/banner.bnr $(BUILD)/icon.icn
	@$(MAKEROM) -f cia -o $@ -elf $(TARGET).elf -rsf cia/app.rsf -target t -exefslogo \
		-icon $(BUILD)/icon.icn -banner $(BUILD)/banner.bnr -ver $(TITLE_VER)
	@echo "  BUILT $@"

clean:
	rm -rf $(BUILD) $(TARGET).elf $(TARGET).smdh $(TARGET).3dsx $(TARGET).cia

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)
