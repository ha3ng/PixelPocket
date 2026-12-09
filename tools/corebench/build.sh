#!/bin/bash
# Build the native harness from the core sources.
#   build.sh <core dir> <out binary> [extra flags]
set -e
CORE="$1"; OUT="$2"; shift 2; EXTRA="$*"
G=$CORE/libgambatte; L=$G/libretro-common
HERE="$(cd "$(dirname "$0")" && pwd)"
OBJ="$OUT.obj"; mkdir -p "$OBJ"; rm -f "$OBJ"/*.o
DEF="-D__LIBRETRO__ -DHAVE_STDINT_H -DHAVE_INTTYPES_H -DCC_RESAMPLER_NO_HIGHPASS -DVIDEO_RGB565 -DNDEBUG"
INC="-I$G/src -I$G/include -I$CORE/common -I$CORE/common/resample -I$G/libretro -I$L/include"
CF="-O2 -g -w $EXTRA"
for f in libretro/gambatte_log.c libretro/blipper.c libretro/cc_resampler.c \
  libretro-common/compat/compat_posix_string.c libretro-common/compat/compat_strcasestr.c \
  libretro-common/compat/compat_strl.c libretro-common/compat/fopen_utf8.c \
  libretro-common/encodings/encoding_utf.c libretro-common/file/file_path.c \
  libretro-common/file/file_path_io.c libretro-common/streams/file_stream.c \
  libretro-common/streams/file_stream_transforms.c libretro-common/string/stdstring.c \
  libretro-common/time/rtime.c libretro-common/vfs/vfs_implementation.c; do
  clang $CF $DEF $INC -c $G/$f -o "$OBJ/$(basename $f).o" &
done; wait
for f in src/bootloader.cpp src/cpu.cpp src/gambatte.cpp src/initstate.cpp src/interrupter.cpp \
  src/interruptrequester.cpp src/gambatte-memory.cpp src/sound.cpp src/statesaver.cpp src/tima.cpp \
  src/video.cpp src/video_libretro.cpp src/mem/cartridge.cpp src/mem/cartridge_libretro.cpp \
  src/mem/huc3.cpp src/mem/memptrs.cpp src/mem/rtc.cpp src/sound/channel1.cpp src/sound/channel2.cpp \
  src/sound/channel3.cpp src/sound/channel4.cpp src/sound/duty_unit.cpp src/sound/envelope_unit.cpp \
  src/sound/length_counter.cpp src/video/ly_counter.cpp src/video/lyc_irq.cpp \
  src/video/next_m0_time.cpp src/video/ppu.cpp src/video/sprite_mapper.cpp libretro/libretro.cpp; do
  clang++ $CF -std=gnu++11 -fno-exceptions -fno-rtti $DEF $INC -c $G/$f -o "$OBJ/$(echo $f | tr / _).o" &
done; wait
clang $CF $DEF $INC -c "$HERE/harness.c" -o "$OBJ/harness.o"
clang++ "$OBJ"/*.o -o "$OUT"
echo "built $OUT"
