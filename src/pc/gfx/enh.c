/*
 * Side tables for the picture enhancements (see enh.h).
 *
 * SwRotTransPers reports every projected vertex here with its exact
 * position (16.16 fixed point) and its effective depth. Two tables hold them:
 *
 * - the position table, rebuilt every game frame, maps the rounded result
 *   the game works with (x, y, z) to the exact values. The renderer only
 *   sees rounded vertices in the primitives and looks them up here. Two
 *   different vertices that round to the very same x, y and z are at most a
 *   pixel apart, so a mix-up between them is harmless.
 *
 * - the identity table maps a vertex of the scene to where it was in the
 *   previous game frame, for interpolated frames. World vertices are keyed
 *   by their coordinates (the level does not move), object vertices by the
 *   object and their order in its model. A vertex with no match is simply
 *   not interpolated.
 */
#include "enh.h"
#include <string.h>

int enh_flags = ENH_ALL;

#ifdef __EMSCRIPTEN__

#define POS_BITS 17
#define POS_SIZE (1 << POS_BITS)
#define ID_BITS 17
#define ID_SIZE (1 << ID_BITS)
#define PROBES 8

typedef struct {
  int32_t x, y, z;
  uint32_t gen;
  enh_vert v;
} pos_entry;

typedef struct {
  uint32_t id;
  uint32_t gen; /* frame of cur */
  float x, y, w; /* in frame gen */
  uint32_t pgen; /* frame of the previous values */
  float px, py, pw;
} id_entry;

static pos_entry pos_table[POS_SIZE];
static id_entry id_table[ID_SIZE];
static uint32_t frame = 2;

float enh_max_w = 0, enh_last_max_w = 0;
static int key_mode = ENH_KEY_NONE;
static uint32_t key_obj = 0;
static int key_seq = 0;

static inline uint32_t mix(uint32_t h, uint32_t v) {
  h ^= v + 0x9E3779B9u + (h << 6) + (h >> 2);
  return h;
}

static inline uint32_t fin(uint32_t h) {
  h ^= h >> 16; h *= 0x7FEB352Du;
  h ^= h >> 15; h *= 0x846CA68Bu;
  h ^= h >> 16;
  return h;
}

void EnhKeyMode(int mode, const void *obj) {
  key_mode = mode;
  key_obj = (uint32_t)(uintptr_t)obj;
  key_seq = 0;
}

void EnhKeySeq(int seq) {
  key_seq = seq;
}

/* records the identity of a vertex for this frame and returns where it was
   in the previous one */
static int IdRecord(uint32_t id, float x, float y, float w, float *px, float *py, float *pw) {
  uint32_t h = fin(id), i, n;
  id_entry *e, *spare = 0;

  if (id == 0) { id = 1; }
  for (n=0;n<PROBES;n++) {
    i = (h + n) & (ID_SIZE-1);
    e = &id_table[i];
    if (e->id == id) {
      if (e->gen != frame) { /* first sighting in this frame */
        e->pgen = e->gen; e->px = e->x; e->py = e->y; e->pw = e->w;
        e->gen = frame; e->x = x; e->y = y; e->w = w;
      }
      if (e->pgen + 1 != frame) { return 0; }
      *px = e->px; *py = e->py; *pw = e->pw;
      return 1;
    }
    if (!spare && (e->id == 0 || e->gen + 1 < frame)) { spare = e; }
  }
  if (spare) {
    spare->id = id; spare->gen = frame; spare->pgen = 0;
    spare->x = x; spare->y = y; spare->w = w;
  }
  return 0;
}

void EnhRecord(int32_t ix, int32_t iy, int32_t iz,
  const int32_t *in, const int32_t *trans, int64_t sx, int64_t sy, float w) {
  uint32_t h, i, n, id;
  pos_entry *e;
  enh_vert v;

  if (w > enh_max_w) { enh_max_w = w; }
  v.x = (float)((double)sx / 65536.0);
  v.y = (float)((double)sy / 65536.0);
  v.w = w;
  v.has_prev = 0;
  v.px = v.x; v.py = v.y; v.pw = v.w;
  if (key_mode == ENH_KEY_WORLD) {
    id = mix(mix(mix(mix(mix(mix(1, in[0]), in[1]), in[2]), trans[0]), trans[1]), trans[2]);
    v.has_prev = IdRecord(id, v.x, v.y, v.w, &v.px, &v.py, &v.pw);
  }
  else if (key_mode == ENH_KEY_OBJECT) {
    id = mix(mix(2, key_obj), key_seq);
    key_seq++;
    v.has_prev = IdRecord(id, v.x, v.y, v.w, &v.px, &v.py, &v.pw);
  }
  h = fin(mix(mix(mix(7, ix), iy), iz));
  for (n=0;n<PROBES;n++) {
    i = (h + n) & (POS_SIZE-1);
    e = &pos_table[i];
    if (e->gen != frame || (e->x == ix && e->y == iy && e->z == iz)) {
      e->x = ix; e->y = iy; e->z = iz; e->gen = frame;
      e->v = v;
      return;
    }
  }
}

int EnhLookup(int32_t ix, int32_t iy, int32_t iz, enh_vert *out) {
  uint32_t h, i, n;
  pos_entry *e;

  h = fin(mix(mix(mix(7, ix), iy), iz));
  for (n=0;n<PROBES;n++) {
    i = (h + n) & (POS_SIZE-1);
    e = &pos_table[i];
    if (e->gen != frame) { return 0; }
    if (e->x == ix && e->y == iy && e->z == iz) {
      *out = e->v;
      return 1;
    }
  }
  return 0;
}

void EnhEndFrame() {
  enh_last_max_w = enh_max_w; enh_max_w = 0;
  frame++;
}

#endif /* __EMSCRIPTEN__ */
