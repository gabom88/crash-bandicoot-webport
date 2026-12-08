/* Mods of the web port, switched on from the launcher (c1web.js).
 *
 *   infinite lives  - the life counter never drops below 4
 *   aku aku         - Crash starts each life with 1 or 2 masks of protection,
 *                     3 (the masks' invincibility, for its usual 7.5 s) or
 *                     "god" (invincible with 3 masks, always)
 *   run             - holding Square makes Crash run faster (Square no longer
 *                     spins; Circle still does); a jump keeps that speed
 *   double jump     - a second jump in the air, once per jump
 *   infinite jumps  - Crash can jump again in the air, as often as wanted
 *   far view        - no fog and a farther draw distance
 *
 * The engine calls the hooks below (pad.c, gool.c, gfx.c, main.c); the page
 * reads the counters for its on-screen display with WebModsInfo. */
#include <emscripten.h>
#include "common.h"
#include "globals.h"
#include "gool.h"
#include "pad.h"
#include "pc/pad.h"
#include "ns.h"
extern ns_struct ns;

extern gool_object *crash;
extern uint32_t frames_elapsed;
extern pad pads[2];

int web_mod_nofog; /* soft.c: no distance fog */
static int mod_lives, mod_masks, mod_run, mod_double, mod_far, mod_infjump, mod_complete;
int web_complete_level = 0x40; /* map entries counted as done by the 100% mod */
static int god_masks_done; /* masks 3: invincibility given for this life, back to 2 after */
#define MASKS_GOD 4
static int run_held;      /* Square is held (and taken away from the game) */
static int air_frames;    /* frames since Crash left the ground */
static int run_jump;      /* the jump started while running */
static int jump_vel;      /* upward speed of Crash's last normal jump */
static int double_used;   /* the second jump of this jump is spent */
static gool_object *seen_crash;

EMSCRIPTEN_KEEPALIVE void WebSetMods(int lives, int masks, int run, int dbl, int far, int infjump, int complete, int nofog) {
  mod_lives = lives; mod_masks = masks; mod_run = run; mod_double = dbl; mod_far = far;
  mod_infjump = infjump; mod_complete = complete; web_mod_nofog = nofog;
}

/* 100% mod: every level done, every gem and key taken */
EMSCRIPTEN_KEEPALIVE void WebCompleteLevel(int n) { web_complete_level = n; }
static void WebModsComplete(void) {
  if (!mod_complete) { return; }
  item_pool1 = 0xFFFFFFFF;
  item_pool2 = 0xFFFFFFFF;
  if (level_count < web_complete_level) { level_count = web_complete_level; }
  if (levels_unlocked < web_complete_level) { levels_unlocked = web_complete_level; }
}

/* counters for the page's display: fruit, lives, boxes, masks, playing? */
EMSCRIPTEN_KEEPALIVE int *WebModsInfo(void) {
  static int info[13];
  info[0] = fruit_count >> 8;
  info[1] = life_count >> 8;
  info[2] = box_count >> 8;
  info[3] = (int)health >> 8;
  info[4] = game_state == GAME_STATE_PLAYING && crash != 0;
  info[5] = ns.ldat ? ns.ldat->lid : -1;
  info[6] = crash ? crash->trans.y : 0;   /* for tests and the debug panel */
  info[7] = crash ? crash->speed : 0;
  info[8] = air_frames; info[9] = jump_vel; info[10] = double_used;
  info[11] = crash ? (int)crash->state_flags : 0;
  info[3] = (int)health >> 8;
  info[12] = crash ? (int)crash->invincibility_state : -1;
  return info;
}

/* pad.c, after the held buttons of pad 1 are read */
void WebModsPad(pad *p) {
  run_held = mod_run && (p->held & PAD_SQUARE);
  if (mod_run) { p->held &= ~PAD_SQUARE; }
}

int WebModsFarView(void) { return mod_far; }

/* gool.c, speed limit of an object moved by the pad */
int32_t WebModsMaxSpeed(gool_object *obj, int32_t max_speed, int air) {
  if (obj != crash || !mod_run) { return max_speed; }
  if (air ? run_jump : run_held) { return max_speed * 8 / 5; }
  return max_speed;
}
int32_t WebModsAccel(gool_object *obj, int32_t accel, int air) {
  if (obj != crash || !mod_run) { return accel; }
  if (air ? run_jump : run_held) { return accel * 3 / 2; }
  return accel;
}

/* gool.c, after the physics of an object */
void WebModsPhysics(gool_object *obj) {
  int grounded;

  if (obj != crash) { return; }
  grounded = (obj->state_flags & GOOL_FLAG_GROUND_STATE) || (obj->status_a & 1);
  if (grounded) {
    air_frames = 0;
    double_used = 0;
    run_jump = run_held;
    return;
  }
  ++air_frames;
  /* the first frames going up after leaving the ground: the jump's speed */
  if (air_frames <= 2 && obj->velocity.y > 0 && !double_used) {
    if (obj->velocity.y > jump_vel || air_frames == 1) { jump_vel = obj->velocity.y; }
  }
  if ((mod_infjump || (mod_double && !double_used)) && air_frames > 3 && jump_vel > 0
    && (pads[0].tapped & PAD_CROSS) && game_state == GAME_STATE_PLAYING) {
    obj->velocity.y = jump_vel;
    double_used = 1;
  }
}

/* main.c, once per frame */
void WebModsFrame(void) {
  WebModsComplete();
  if (game_state != GAME_STATE_PLAYING) { return; }
  if (mod_lives && life_count < (4 << 8)) { life_count = 4 << 8; } /* counters are 8.8 fixed point */
  /* a new Crash (level start, checkpoint, new life): give the masks */
  if (crash && crash != seen_crash) {
    seen_crash = crash;
    god_masks_done = 0;
    if (mod_masks >= 3) {
      /* the third mask: as when it is collected, invincible for a while */
      health = 3 << 8;
      crash->invincibility_state = 3;
      crash->invincibility_stamp = frames_elapsed;
    }
    else if (mod_masks && (int)health < (mod_masks << 8)) { health = mod_masks << 8; }
  }
  if (crash && mod_masks == MASKS_GOD) {
    /* always invincible: the timer is kept from running out */
    health = 3 << 8;
    if (crash->invincibility_state == 0 || crash->invincibility_state == 3) {
      crash->invincibility_state = 3;
      crash->invincibility_stamp = frames_elapsed;
    }
  }
  else if (crash && mod_masks == 3 && !god_masks_done && crash->invincibility_state != 3) {
    god_masks_done = 1; /* the invincibility ran out: two masks remain, as in the game */
    if ((int)health > (2 << 8)) { health = 2 << 8; }
  }
  if (!crash) { seen_crash = 0; }
}

/* lists the objects of the level in the log (debug panel), to find the
   models a level has */
extern gool_handle handles[8];
extern int GoolObjectHandleTraverseTreePreorder(gool_object*, int (*)(gool_object*,int), int);
#include <stdio.h>
#include "formats/gool.h"
static int WebModsListOne(gool_object *obj, int arg) {
  gool_header *h;
  gool_anim *a;
  if (!obj->global) { return 0; }
  h = (gool_header*)obj->global->items[0];
  a = (gool_anim*)obj->anim_seq;
  printf("obj type=%d cat=0x%x anim=%s len=%d frame=%d%s\n", (int)h->type, (int)h->category,
    a && a->type == 1 ? NSEIDToString(a->v.eid) : "-", a ? a->length : 0, (int)(obj->anim_frame >> 8),
    obj == crash ? " (crash)" : "");
  return 0;
}
EMSCRIPTEN_KEEPALIVE void WebModsListObjects(void) {
  int i;
  for (i = 0; i < 8; i++)
    GoolObjectHandleTraverseTreePreorder((gool_object*)&handles[i], WebModsListOne, 0);
}


/* object pool use, for the debug panel: [free, per handle 0..7] */
extern gool_handle free_objects;
static int web_obj_counts[9];
static int WebCountOne(gool_object *obj, int arg) { web_obj_counts[arg]++; return 0; }
EMSCRIPTEN_KEEPALIVE int *WebObjectCounts(void) {
  gool_object *o;
  int i;
  for (i = 0; i < 9; i++) { web_obj_counts[i] = 0; }
  for (o = GoolObjectGetChildren((gool_object*)&free_objects); o; o = o->sibling) { web_obj_counts[0]++; }
  for (i = 0; i < 8; i++)
    GoolObjectHandleTraverseTreePreorder((gool_object*)&handles[i], WebCountOne, i + 1);
  return web_obj_counts;
}

