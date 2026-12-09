// Pixel Pocket: records which positions of the PSG sample buffer the
// channels wrote to (one bit per sample), so the frontend resampler can skip
// the long runs where the output does not change instead of scanning them.
#ifndef PP_SOUND_MARK_H
#define PP_SOUND_MARK_H

#include <stdint.h>

namespace gambatte {

struct SoundMarks {
	uint32_t *bits;                 // bit i set: buffer[i] may hold a delta
	uint_least32_t const *base;     // start of the sample buffer
};

extern SoundMarks pp_soundMarks;

static inline void ppMark(uint_least32_t const *p) {
	unsigned long const i = static_cast<unsigned long>(p - pp_soundMarks.base);
	pp_soundMarks.bits[i >> 5] |= 1u << (i & 31);
}

}

#endif
