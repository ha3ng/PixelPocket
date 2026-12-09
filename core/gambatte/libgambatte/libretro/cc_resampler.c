/*
 * Convoluted Cosine Resampler
 * Copyright (C) 2014 - Bouhlel Ali ( aliaspider@gmail.com )
 *
 * licence: GPLv3
 *
 * Module state and function definitions split out from
 * cc_resampler.h so there is exactly one instance of each
 * variable across the build (the previous header-only layout
 * silently produced one copy per including translation unit).
 */

#include "cc_resampler.h"

#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Module state. File-static here means exactly one instance,
 * because cc_resampler.c is compiled exactly once. */
unsigned int CC_accumulated_samples = 0;

#ifdef _MIPS_ARCH_ALLEGREX
void CC_init(void)
{
   CC_accumulated_samples = 0;

   __asm__ (
   ".set    push                   \n"
   ".set    noreorder              \n"
   "vzero.q c030                   \n"
#ifndef CC_RESAMPLER_NO_HIGHPASS
   "vzero.p c020                   \n"
   "vmul.s  s022, s022[2], s022[2] \n"
   "vmul.s  s022, s022   , s022[3] \n"
   "vadd.s  s022, s022   , s022[2] \n" /* s022 = 14 */
   "vexp2.s s022, s022[-X]         \n" /* s022 = 2^-14 */
#endif
   ".set    pop                    \n"
   );

}

void CC_renderaudio(audio_frame_t* sound_buf, unsigned samples)
{
   static const float CC_kernel[64]=
   {
      0.00000000000000, 0.00006103515625, 0.00030517578125, 0.00067138671875,
      0.00115966796875, 0.00183105468750, 0.00262451171875, 0.00354003906250,
      0.00457763671875, 0.00567626953125, 0.00689697265625, 0.00823974609375,
      0.00964355468750, 0.01104736328125, 0.01257324218750, 0.01403808593750,
      0.01562500000000, 0.01715087890625, 0.01861572265625, 0.02014160156250,
      0.02154541015625, 0.02294921875000, 0.02429199218750, 0.02551269531250,
      0.02661132812500, 0.02764892578125, 0.02856445312500, 0.02935791015625,
      0.03002929687500, 0.03051757812500, 0.03088378906250, 0.03112792968750,
      0.03118896484375, 0.03112792968750, 0.03088378906250, 0.03051757812500,
      0.03002929687500, 0.02935791015625, 0.02856445312500, 0.02764892578125,
      0.02661132812500, 0.02551269531250, 0.02429199218750, 0.02294921875000,
      0.02154541015625, 0.02014160156250, 0.01861572265625, 0.01715087890625,
      0.01562500000000, 0.01403808593750, 0.01257324218750, 0.01104736328125,
      0.00964355468750, 0.00823974609375, 0.00689697265625, 0.00567626953125,
      0.00457763671875, 0.00354003906250, 0.00262451171875, 0.00183105468750,
      0.00115966796875, 0.00067138671875, 0.00030517578125, 0.00006103515625
   };

   static uint32_t out_buf[512];
   unsigned i;
   unsigned int write_pos = 0;

   for (i=0; i!=samples; i++)
   {
      __asm__ (
      ".set    push                                 \n"
      ".set    noreorder                            \n"

      "lv.s    s000,   0(%1)                        \n"   /* s000 = sound_buf[i] */
      "lv.s    s002,   0(%0)                        \n"   /* s002 = CC_kernel[CC_accumulated_samples] */
      "lv.s    s003, 128(%0)                        \n"   /* s003 = CC_kernel[CC_accumulated_samples + 32] */

      "vs2i.s  c000, s000                           \n"   /* s000 = sound_buf[i].l<<16    , s001 = sound_buf[i].r << 16 */
      "vi2f.p  c000, c000,  16                      \n"   /* s000 = (float) sound_buf[i].l, s001 = (float) sound_buf[i].r */
      "vmul.q  c000, c000[X,Y,X,Y], c000[W,W,Z,Z]   \n"   /* c000 : current.l, current.r, next.l, next.r */
      "vadd.q  c030, c030, c000                     \n"   /* c030 : current.l, current.r, next.l, next.r (accumulated) */

      ".set         pop\n"
      ::"r" (CC_kernel+CC_accumulated_samples),"r" (sound_buf+i)
      );

      CC_accumulated_samples++;
      if (CC_accumulated_samples == 32)
      {
         CC_accumulated_samples = 0;

         __asm__ (
         ".set    push                  \n"
         ".set    noreorder             \n"

#ifdef CC_RESAMPLER_NO_HIGHPASS
         "vf2in.p c000, c030, 16        \n"
#else
         "vsub.p  c000, c030, c020      \n"
         "vmul.p  c002, c000, c022[X,X] \n"
         "vadd.p  c020, c020, c002      \n"
         "vf2in.p c000, c000, 16        \n"
#endif

         "vi2s.p  s000, c000            \n"
         "sv.s    s000,   %0            \n"
         "vmov.q  c030, c030[Z,W,0,0]   \n"

         ".set    pop\n"
         :"=m"(out_buf[write_pos++])
         );

         if (write_pos == 512)
         {
            audio_out_buffer_write((int16_t*)out_buf, 512);
            write_pos = 0;
         }
      }
   }

   if (write_pos > 0)
      audio_out_buffer_write((int16_t*)out_buf, write_pos);
}
#else /* !_MIPS_ARCH_ALLEGREX */

#ifndef CC_RESAMPLER_NO_HIGHPASS
static int16_t CC_prevsmpl_l = 0;
static int16_t CC_prevsmpl_r = 0;
static int32_t CC_highpass_l = 0;
static int32_t CC_highpass_r = 0;
#endif

static int32_t CC_current_l = 0;
static int32_t CC_current_r = 0;
static int32_t CC_next_l    = 0;
static int32_t CC_next_r    = 0;

void CC_init(void)
{
#ifndef CC_RESAMPLER_NO_HIGHPASS
   CC_prevsmpl_l = 0;
   CC_prevsmpl_r = 0;
   CC_highpass_l = 0;
   CC_highpass_r = 0;
#endif
   CC_accumulated_samples = 0;
   CC_current_l = 0;
   CC_current_r = 0;
   CC_next_l    = 0;
   CC_next_r    = 0;
}

void CC_renderaudio(audio_frame_t* sound_buf, unsigned samples)
{
   static const int16_t CC_kernel[32]=
   {
      0x0800, 0x07fb, 0x07eb, 0x07d3, 0x07b3, 0x0787, 0x0753, 0x0717,
      0x06d3, 0x068b, 0x063b, 0x05e2, 0x0586, 0x052a, 0x04c6, 0x0466,
      0x0402, 0x0399, 0x0339, 0x02d5, 0x0279, 0x021d, 0x01c4, 0x0174,
      0x012c, 0x00e8, 0x00ac, 0x0078, 0x004c, 0x002c, 0x0014, 0x0004
   };
   static const int16_t CC_kernel_r[32]=
   {
      0x0000, 0x0004, 0x0014, 0x002c, 0x004c, 0x0078, 0x00ac, 0x00e8,
      0x012c, 0x0174, 0x01c4, 0x021d, 0x0279, 0x02d5, 0x0339, 0x0399,
      0x0402, 0x0466, 0x04c6, 0x052a, 0x0586, 0x05e2, 0x063b, 0x068b,
      0x06d3, 0x0717, 0x0753, 0x0787, 0x07b3, 0x07d3, 0x07eb, 0x07fb
   };

   static int16_t out_buf[2048];
   unsigned i;

   unsigned int accumulated_samples = CC_accumulated_samples;
   unsigned int write_pos = 0;
   int32_t current_l = CC_current_l;
   int32_t current_r = CC_current_r;
   int32_t next_l    = CC_next_l;
   int32_t next_r    = CC_next_r;

   for (i=0; i!=samples; i++)
   {
      current_l += sound_buf[i].l * CC_kernel[accumulated_samples];
      current_r += sound_buf[i].r * CC_kernel[accumulated_samples];
      next_l    += sound_buf[i].l * CC_kernel_r[accumulated_samples];
      next_r    += sound_buf[i].r * CC_kernel_r[accumulated_samples];

      accumulated_samples++;
      if (accumulated_samples == 32)
      {
#ifdef CC_RESAMPLER_NO_HIGHPASS
         out_buf[write_pos++] = (current_l>>16);
         out_buf[write_pos++] = (current_r>>16);
#else
         {
            int16_t sample_l = (current_l>>16);
            int32_t tmp_l = CC_highpass_l + ((sample_l-CC_prevsmpl_l)<<8);
            CC_highpass_l = tmp_l - (tmp_l>>8);
            CC_prevsmpl_l = sample_l;
            out_buf[write_pos++] = ((CC_highpass_l+128)>>8);
         }
         {
            int16_t sample_r = (current_r>>16);
            int32_t tmp_r = CC_highpass_r + ((sample_r-CC_prevsmpl_r)<<8);
            CC_highpass_r = tmp_r - (tmp_r>>8);
            CC_prevsmpl_r = sample_r;
            out_buf[write_pos++] = ((CC_highpass_r+128)>>8);
         }
#endif
         accumulated_samples = 0;
         current_l = next_l;
         current_r = next_r;
         next_l = 0;
         next_r = 0;

         if (write_pos == 2048)
         {
            audio_out_buffer_write(out_buf, 1024);
            write_pos = 0;
         }
      }
   }

   if (write_pos > 0)
      audio_out_buffer_write(out_buf, write_pos >> 1);

   CC_accumulated_samples = accumulated_samples;
   CC_current_l = current_l;
   CC_current_r = current_r;
   CC_next_l    = next_l;
   CC_next_r    = next_r;
}

/* ---------------------------------------------------------------------
 * Pixel Pocket: fused integrate + resample.
 *
 * The PSG produces ~2 MHz output as per-sample deltas (mostly zero: Game
 * Boy channels are square waves). The original path first integrated the
 * deltas into samples in place (PSG::fillBuffer) and then ran
 * CC_renderaudio over every sample: two full passes and four multiplies
 * per sample. Here the running sum is kept as we go, and a constant
 * stretch [p, q) inside a 32-sample window contributes
 *     value * (sum of kernel[p..q-1])
 * which prefix sums of the kernels give in one step. Integer arithmetic
 * is exact, so the output is bit-identical to CC_renderaudio's. */

static const int16_t CC_k[32] = {
   0x0800, 0x07fb, 0x07eb, 0x07d3, 0x07b3, 0x0787, 0x0753, 0x0717,
   0x06d3, 0x068b, 0x063b, 0x05e2, 0x0586, 0x052a, 0x04c6, 0x0466,
   0x0402, 0x0399, 0x0339, 0x02d5, 0x0279, 0x021d, 0x01c4, 0x0174,
   0x012c, 0x00e8, 0x00ac, 0x0078, 0x004c, 0x002c, 0x0014, 0x0004
};
static const int16_t CC_kr[32] = {
   0x0000, 0x0004, 0x0014, 0x002c, 0x004c, 0x0078, 0x00ac, 0x00e8,
   0x012c, 0x0174, 0x01c4, 0x021d, 0x0279, 0x02d5, 0x0339, 0x0399,
   0x0402, 0x0466, 0x04c6, 0x052a, 0x0586, 0x05e2, 0x063b, 0x068b,
   0x06d3, 0x0717, 0x0753, 0x0787, 0x07b3, 0x07d3, 0x07eb, 0x07fb
};
static int32_t CC_kp[33], CC_krp[33];   /* prefix sums of the kernels */
static int CC_tables_ready = 0;

static void CC_make_tables(void)
{
   int32_t a = 0, b = 0;
   unsigned i;
   for (i = 0; i < 32; i++) {
      CC_kp[i] = a; CC_krp[i] = b;
      a += CC_k[i]; b += CC_kr[i];
   }
   CC_kp[32] = a; CC_krp[32] = b;
   CC_tables_ready = 1;
}

/* Bits [start, start+len) of the mark bitmap (len 1..32), bit 0 = start. */
static inline uint32_t CC_mark_bits(const uint32_t *bits, unsigned start, unsigned len)
{
   unsigned sh = start & 31;
   const uint32_t *w = bits + (start >> 5);
   uint32_t v = w[0] >> sh;
   if (sh && sh + len > 32)
      v |= w[1] << (32 - sh);
   if (len < 32)
      v &= (1u << len) - 1;
   return v;
}

void CC_renderdeltas(uint32_t *d, unsigned samples, uint32_t *rsum, uint32_t *marks)
{
#if defined(PP_NO_AUDIO_TEST) || defined(PP_NO_RESAMPLE_TEST)
   return; /* measurement builds only */
#endif
   static int16_t out_buf[2048];
   unsigned write_pos = 0;
   unsigned a = CC_accumulated_samples;      /* position inside the window */
   unsigned i = 0;                           /* input index */
   /* unsigned accumulators: wrap-around is defined and matches int32 math */
   uint32_t cl = (uint32_t)CC_current_l, cr = (uint32_t)CC_current_r;
   uint32_t nl = (uint32_t)CC_next_l,    nr = (uint32_t)CC_next_r;
   uint32_t sum = *rsum;
   uint32_t s = sum ^ 0x8000;
   int32_t L = (int16_t)(s & 0xFFFF), R = (int16_t)(s >> 16);

   if (!CC_tables_ready)
      CC_make_tables();
   {
   const uint32_t CCK32 = (uint32_t)CC_kp[32], CCKR32 = (uint32_t)CC_krp[32];

   while (i < samples)
   {
      unsigned aend;
      unsigned len, p;
      uint32_t m;

      aend = a + (samples - i);
      p = a;
      if (aend > 32)
         aend = 32;
      len = aend - a;

      /* only the positions the PSG channels wrote can hold a delta */
      m = marks ? CC_mark_bits(marks, i, len) : (len < 32 ? (1u << len) - 1 : 0xFFFFFFFFu);

      /* Whole window without any change (silence, most of normal music):
       * one constant run [0, 32), same arithmetic as below, fewer loads. */
      if (!m && len == 32)
      {
         out_buf[write_pos++] = (int16_t)((int32_t)(cl + (uint32_t)L * CCK32) >> 16);
         out_buf[write_pos++] = (int16_t)((int32_t)(cr + (uint32_t)R * CCK32) >> 16);
         cl = nl + (uint32_t)L * CCKR32;
         cr = nr + (uint32_t)R * CCKR32;
         nl = 0; nr = 0;
         i += 32;
         if (write_pos == 2048)
         {
            audio_out_buffer_write(out_buf, 1024);
            write_pos = 0;
         }
         continue;
      }
      while (m)
      {
         unsigned t = (unsigned)__builtin_ctz(m);
         uint32_t dv = d[i + t];
         m &= m - 1;
         d[i + t] = 0;            /* consumed: leave the buffer clear for the PSG */
         if (dv)
         {
            unsigned q = a + t;
            uint32_t k1 = (uint32_t)(CC_kp[q] - CC_kp[p]);
            uint32_t k2 = (uint32_t)(CC_krp[q] - CC_krp[p]);
            cl += (uint32_t)L * k1; cr += (uint32_t)R * k1;
            nl += (uint32_t)L * k2; nr += (uint32_t)R * k2;
            sum += dv;
            s = sum ^ 0x8000;
            L = (int16_t)(s & 0xFFFF);
            R = (int16_t)(s >> 16);
            p = q;
         }
      }
      {
         uint32_t k1 = (uint32_t)(CC_kp[aend] - CC_kp[p]);
         uint32_t k2 = (uint32_t)(CC_krp[aend] - CC_krp[p]);
         cl += (uint32_t)L * k1; cr += (uint32_t)R * k1;
         nl += (uint32_t)L * k2; nr += (uint32_t)R * k2;
      }
      i += len;

      if (aend == 32)
      {
         out_buf[write_pos++] = (int16_t)((int32_t)cl >> 16);
         out_buf[write_pos++] = (int16_t)((int32_t)cr >> 16);
         cl = nl; cr = nr;
         nl = 0;  nr = 0;
         a = 0;
         if (write_pos == 2048)
         {
            audio_out_buffer_write(out_buf, 1024);
            write_pos = 0;
         }
      }
      else
         a = aend;
   }

   }
   if (write_pos > 0)
      audio_out_buffer_write(out_buf, write_pos >> 1);

   /* consumed: clear the marks of this chunk */
   if (marks)
      memset(marks, 0, ((samples + 31) >> 5) * sizeof(uint32_t));

   CC_accumulated_samples = a;
   CC_current_l = (int32_t)cl; CC_current_r = (int32_t)cr;
   CC_next_l    = (int32_t)nl; CC_next_r    = (int32_t)nr;
   *rsum = sum;
}

#endif /* _MIPS_ARCH_ALLEGREX */
