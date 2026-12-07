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
