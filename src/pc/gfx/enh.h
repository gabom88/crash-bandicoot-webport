#ifndef _PC_GFX_ENH_H_
#define _PC_GFX_ENH_H_

/*
 * Picture enhancements of the browser port (see enh.c).
 *
 * The game projects every vertex to whole screen pixels and forgets its
 * depth; enh.c keeps the exact projection on the side, keyed by the rounded
 * result, so that the renderer can draw with sub-pixel precision, correct
 * perspective and frames interpolated between two game frames.
 */

#include <stdint.h>

#define ENH_PERSP    0x01 /* perspective-correct textures */
#define ENH_SUBPIXEL 0x02 /* vertices at their exact position (no jitter) */
#define ENH_FILTER   0x04 /* smoothed textures */
#define ENH_POSTFX   0x08 /* bloom and color grading */
#define ENH_INTERP   0x10 /* frames interpolated up to the display rate */
#define ENH_HDTEX    0x20 /* textures upscaled (edge-aware 2x) */
#define ENH_FARVIEW  0x40 /* extended draw distance */
#define ENH_FOG      0x80 /* distance haze */
#define ENH_SHADOW   0x100 /* soft contact shadow under Crash */
#define ENH_RAYS     0x200 /* light shafts from the sky */
#define ENH_WATER    0x400 /* water shimmer */
#define ENH_TINT     0x800 /* per-level color tint */
#define ENH_DITHER   0x1000 /* dithered output (no color banding) */
#define ENH_FXAA     0x2000 /* edge antialiasing */
#define ENH_SHARPEN  0x4000 /* adaptive sharpening */
#define ENH_ALL      0x7FFF

#define ENH_KEY_NONE   0
#define ENH_KEY_WORLD  1 /* static geometry: keyed by its coordinates */
#define ENH_KEY_OBJECT 2 /* an object: keyed by the object and vertex order */

typedef struct {
  float x, y, w;    /* exact screen position and depth */
  float px, py, pw; /* the same vertex in the previous game frame */
  int has_prev;
} enh_vert;

extern int enh_flags;

#ifdef __EMSCRIPTEN__
extern void EnhKeyMode(int mode, const void *obj);
extern void EnhKeySeq(int seq);
extern void EnhRecord(int32_t ix, int32_t iy, int32_t iz,
  const int32_t *in, const int32_t *trans, int64_t sx, int64_t sy, float w);
extern int EnhLookup(int32_t ix, int32_t iy, int32_t iz, enh_vert *out);
extern void EnhEndFrame();
#else
#define EnhKeyMode(m,o)
#define EnhKeySeq(s)
#endif

#endif /* _PC_GFX_ENH_H_ */
