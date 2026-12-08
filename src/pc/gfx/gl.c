/*
 * opengl pc gfx backend
 */
#ifdef __EMSCRIPTEN__
/* web build: WebGL has no fixed-function pipeline, so the primitives are
   batched into a vertex array and drawn with a single GLSL ES 1.00 program */
#define C1_GLES2
#include <emscripten.h>
#include <emscripten/html5.h>
#include <GLES2/gl2.h>

/* Yields to the browser until the next display refresh, so frames are
   presented in step with the screen and DOM events / audio callbacks get a
   chance to run. A hidden tab gets no animation frames: poll slowly instead. */
/* Waits for the next display refresh. While the engine is suspended here
   (asyncify has unwound the call stack into its data buffer, inside the
   heap), the whole wasm heap is a consistent picture of the game: the page
   uses that moment for save states (c1web.js, Module.c1StateReq). A load
   copies a saved heap back, with the asyncify buffer and stack pointer of
   that moment, so the engine resumes exactly where the save was made.
   Returns the ms between the save and now after a load, else 0. */
EM_JS_DEPS(c1state, "$stackSave,$stackRestore,emscripten_resize_heap,malloc,free");
EM_ASYNC_JS(double, WebWaitFrame, (uint32_t top, uint32_t skip, uint32_t skip_size), {
  await new Promise(function(resolve) {
    if (document.hidden) { setTimeout(resolve, 100); return; }
    requestAnimationFrame(function() { resolve(); });
  });
  var q = Module.c1StateReq;
  if (!q) return 0;
  Module.c1StateReq = null;
  try {
    if (q.op === 'save') {
      /* the texture cache [skip, skip + skip_size) is left out (rebuilt) */
      q.done({ parts: [HEAPU8.slice(0, skip), HEAPU8.slice(skip + skip_size, top)], skip: skip, skipSize: skip_size,
               data: Asyncify.currData, sp: stackSave(), now: performance.now() });
      return 0;
    }
    var s = q.state;
    /* id of the export the rewind re-enters: it is numbered per session */
    var rewindId = HEAP32[(Asyncify.currData + 8) >> 2];
    var ids = _malloc(4096), n = _WebGLIds(ids, 0);
    var live = HEAP32.slice(ids >> 2, (ids >> 2) + n);
    _free(ids);
    var end = s.skip + s.skipSize + s.parts[1].length;
    if (s.skip !== skip || s.skipSize !== skip_size) throw new Error('save state layout differs');
    if (end > HEAPU8.length) _emscripten_resize_heap(end);
    HEAPU8.set(s.parts[0], 0);
    HEAPU8.set(s.parts[1], s.skip + s.skipSize);
    if (top > end) HEAPU8.fill(0, end, top);
    ids = _malloc(4096); HEAP32.set(live, ids >> 2); _WebGLIds(ids, 1); _free(ids);
    HEAP32[(s.data + 8) >> 2] = rewindId;
    Asyncify.currData = s.data;
    stackRestore(s.sp);
    q.done(true);
    return performance.now() - s.now;
  } catch (e) { q.fail(e); return 0; }
});

EM_JS(int, document_hidden, (), { return document.hidden ? 1 : 0; });

/* Values shown by the page's debug panel (see WebDebugInfo below). */
static int32_t web_debug[24];
int web_max_bounds = 0, web_max_results = 0;
static double web_resume_time = 0;
#elif defined(_WIN32)
#include <windows.h>
#include <SDL_opengl.h>
#else
#include <GL/gl.h>
#endif

#include <unistd.h>
#include "gl.h"
#include "pcgfx.h"
#include "globals.h"
#include "level.h"
#include "pbak.h"
#include "audio.h"
#include "pc/gfx/tex.h"
#include "pc/time.h"
#include "pc/gfx/enh.h"

#ifdef CFLAGS_GUI
#include "ext/gui.h"
#define CIMGUI_USE_OPENGL2
#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#include "cimgui_impl.h"
#endif

#ifdef _WIN32
/* temporary while testing in vm */
#define glActiveTexture(...)
#define glBlendEquation(...)
#endif

#ifdef __EMSCRIPTEN__
/* sizes of the textures, for the smoothing filter (texture ids are small) */
#define GL_TEX_DIMS 8192
static uint16_t gl_tex_dims[GL_TEX_DIMS][2];
static uint8_t gl_tex_up[GL_TEX_DIMS]; /* upscale factor of the texture */
static int gl_hd_textures = 1; /* textures are being made upscaled */
static float gl_fog_rgb[3] = { 0, 0, 0 }; /* haze (sky) color, see GLSetSceneUniforms */
static float gl_tint[3] = { 1, 1, 1 };

/* Scale2x: each texel becomes 2x2, taking the color of a neighbour where
   two neighbours agree along an edge, which keeps edges sharp and diagonal
   where plain enlarging makes steps. Pixels outside the image repeat the
   border ones. */
static uint32_t *GLScale2x(const uint32_t *src, int w, int h) {
  uint32_t *dst, B, D, E, F, H;
  int x, y, w2;

  dst = malloc((size_t)w*h*16);
  if (!dst) { return 0; }
  w2 = w*2;
  for (y=0;y<h;y++) {
    for (x=0;x<w;x++) {
      E = src[y*w+x];
      B = src[(y>0?y-1:y)*w+x];
      H = src[(y<h-1?y+1:y)*w+x];
      D = src[y*w+(x>0?x-1:x)];
      F = src[y*w+(x<w-1?x+1:x)];
      if (B != H && D != F) {
        dst[(2*y)*w2+2*x]     = D == B ? D : E;
        dst[(2*y)*w2+2*x+1]   = B == F ? F : E;
        dst[(2*y+1)*w2+2*x]   = D == H ? D : E;
        dst[(2*y+1)*w2+2*x+1] = H == F ? F : E;
      }
      else {
        dst[(2*y)*w2+2*x] = dst[(2*y)*w2+2*x+1] = E;
        dst[(2*y+1)*w2+2*x] = dst[(2*y+1)*w2+2*x+1] = E;
      }
    }
  }
  return dst;
}
#endif

int GLCreateTexture(dim2 dim, uint8_t *buf) {
  GLuint texid;

  glGenTextures(1, &texid);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, texid);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, dim.w, dim.h, 0,
    GL_RGBA, GL_UNSIGNED_BYTE, buf);
  glBindTexture(GL_TEXTURE_2D, 0);
#ifdef __EMSCRIPTEN__
  if (texid < GL_TEX_DIMS) { gl_tex_dims[texid][0] = dim.w; gl_tex_dims[texid][1] = dim.h; }
#endif
  return (int)texid;
}

void GLDeleteTexture(int texid) {
  GLuint gl_texid = (GLuint)texid;
  glDeleteTextures(1, &gl_texid);
}

void GLUpdateTexture(int texid, rect2 rect, uint8_t *buf);
#ifdef __EMSCRIPTEN__
/* the level's textures (tex.c), upscaled when ENH_HDTEX is on */
static int GLCreateTextureHD(dim2 dim, uint8_t *buf) {
  uint32_t *up;
  dim2 d2;
  int texid;

  if (!gl_hd_textures || !buf || dim.w > 2048 || dim.h > 2048) { return GLCreateTexture(dim, buf); }
  up = GLScale2x((uint32_t*)buf, dim.w, dim.h);
  if (!up) { return GLCreateTexture(dim, buf); }
  d2.w = dim.w*2; d2.h = dim.h*2;
  texid = GLCreateTexture(d2, (uint8_t*)up);
  free(up);
  if (texid < GL_TEX_DIMS) { gl_tex_up[texid] = 2; }
  return texid;
}

static void GLUpdateTextureHD(int texid, rect2 rect, uint8_t *buf) {
  uint32_t *up;

  if (texid <= 0 || texid >= GL_TEX_DIMS || gl_tex_up[texid] != 2) { GLUpdateTexture(texid, rect, buf); return; }
  up = GLScale2x((uint32_t*)buf, rect.w, rect.h);
  if (!up) { return; }
  glBindTexture(GL_TEXTURE_2D, texid);
  glTexSubImage2D(GL_TEXTURE_2D, 0, rect.x*2, rect.y*2, rect.w*2, rect.h*2,
    GL_RGBA, GL_UNSIGNED_BYTE, up);
  glBindTexture(GL_TEXTURE_2D, 0);
  free(up);
}

static void GLDeleteTextureHD(int texid) {
  if (texid > 0 && texid < GL_TEX_DIMS) { gl_tex_up[texid] = 0; }
  GLDeleteTexture(texid);
}
#define GL_TEX_CALLBACKS GLCreateTextureHD, GLDeleteTextureHD, GLUpdateTextureHD
#else
#define GL_TEX_CALLBACKS GLCreateTexture, GLDeleteTexture, GLUpdateTexture
#endif

void GLUpdateTexture(int texid, rect2 rect, uint8_t *buf) {
  glBindTexture(GL_TEXTURE_2D, texid);
  glTexSubImage2D(GL_TEXTURE_2D, 0, rect.x, rect.y, rect.w, rect.h,
    GL_RGBA, GL_UNSIGNED_BYTE, buf);
  glBindTexture(GL_TEXTURE_2D, 0);
}

#ifdef C1_GLES2
typedef struct {
  float x, y;
  float r, g, b, a;
  float u, v;
  float w;          /* depth, for perspective-correct texturing */
  float box[4];     /* texture region of the triangle (smoothing filter) */
  float kind;       /* 1 = water, 2 = sky (no haze), 3 = both */
} gl_vertex;

#define GL_BATCH_MAX 3072 /* vertices per draw call */

static const char *vs_src =
  "attribute vec2 a_pos;\n"
  "attribute vec4 a_color;\n"
  "attribute vec2 a_uv;\n"
  "attribute float a_w;\n"
  "attribute vec4 a_box;\n"
  "attribute float a_kind;\n"
  "varying float v_kind;\n"
  "varying float v_depth;\n"
  "uniform vec2 u_scale;\n"
  "uniform vec2 u_offset;\n"
  "varying vec4 v_color;\n"
  "varying vec2 v_uv;\n"
  "varying vec4 v_box;\n"
  "void main() {\n"
  "  v_color = a_color;\n"
  "  v_uv = a_uv;\n"
  "  v_box = a_box;\n"
  "  v_kind = a_kind;\n"
  "  v_depth = a_w * 256.0;\n"
  /* a vertex at depth w: the GPU divides by w again, interpolating the
     texture coordinates with perspective instead of linearly */
  "  gl_Position = vec4((a_pos - u_offset) * u_scale * a_w, 0.0, a_w);\n"
  "}\n";

/* u_texscale: 0 = untextured, otherwise the texture is modulated by the
   vertex color and its rgb is scaled by this factor (GL_RGB_SCALE equivalent).
   u_filter: smooth the texture. The colors of the four nearest texels are
   blended (texels that are transparent do not count), kept inside the
   region of the texture that the triangle uses so that the neighbours in
   the texture page do not bleed in; the transparency is the nearest
   texel's, so cut-out shapes stay exactly as they were. */
static const char *fs_src =
  "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
  "precision highp float;\n"
  "#else\n"
  "precision mediump float;\n"
  "#endif\n"
  "uniform sampler2D u_tex;\n"
  "uniform float u_texscale;\n"
  "uniform float u_filter;\n"
  "uniform vec2 u_texsize;\n"
  "uniform float u_up;\n"
  "uniform vec4 u_fog;\n"      /* rgb, strength */
  "uniform vec2 u_fogrange;\n" /* depth where the haze starts and is full */
  "uniform float u_blendadd;\n" /* additive or subtractive blending: haze fades it */
  "uniform float u_time;\n"
  "uniform float u_water;\n"
  "uniform float u_solid;\n"
  "uniform float u_soft;\n"
  "uniform vec4 u_vp;\n"
  "varying vec4 v_color;\n"
  "varying vec2 v_uv;\n"
  "varying vec4 v_box;\n"
  "varying float v_kind;\n"
  "varying float v_depth;\n"
  "vec4 tx(vec2 p) { return texture2D(u_tex, p / u_texsize); }\n"
  "void main() {\n"
  "  vec4 c = v_color;\n"
  "  if (u_texscale > 0.0) {\n"
  "    vec4 t = texture2D(u_tex, v_uv);\n"
  "    if (u_filter > 0.0) {\n"
  "      vec2 p = v_uv * u_texsize - 0.5;\n"
  "      vec2 lo = v_box.xy * u_texsize + 0.5;\n"
  "      vec2 hi = max(lo, v_box.zw * u_texsize + u_up - 0.5);\n"
  "      vec2 f = fract(p);\n"
  "      vec2 b0 = clamp(floor(p) + 0.5, lo, hi);\n"
  "      vec2 b1 = clamp(floor(p) + 1.5, lo, hi);\n"
  "      vec4 t00 = tx(b0), t10 = tx(vec2(b1.x, b0.y));\n"
  "      vec4 t01 = tx(vec2(b0.x, b1.y)), t11 = tx(b1);\n"
  "      float w00 = (1.0-f.x)*(1.0-f.y)*step(0.002, t00.a);\n"
  "      float w10 = f.x*(1.0-f.y)*step(0.002, t10.a);\n"
  "      float w01 = (1.0-f.x)*f.y*step(0.002, t01.a);\n"
  "      float w11 = f.x*f.y*step(0.002, t11.a);\n"
  "      float ws = w00 + w10 + w01 + w11;\n"
  "      if (ws > 0.0 && t.a > 0.0)\n"
  "        t.rgb = (t00.rgb*w00 + t10.rgb*w10 + t01.rgb*w01 + t11.rgb*w11) / ws;\n"
  "    }\n"
  "    c = vec4(min(t.rgb * c.rgb * u_texscale, 1.0), t.a * c.a);\n"
  "  }\n"
  /* water: moving glints and a little of the sky's color */
  "  if (u_water > 0.0 && (v_kind == 1.0 || v_kind == 3.0)) {\n"
  "    vec2 q = gl_FragCoord.xy / 16.0;\n"
  "    float s = sin(q.x * 0.9 + u_time * 1.7 + sin(q.y * 0.7 + u_time)) * sin(q.y * 1.3 - u_time * 1.3 + sin(q.x * 0.5));\n"
  "    float g = pow(max(s, 0.0), 5.0);\n"
  "    c.rgb = mix(c.rgb, u_fog.rgb, 0.12) + g * 0.22;\n"
  "  }\n"
  /* distance haze, not on the sky */
  "  if (u_fog.a > 0.0 && v_kind < 2.0) {\n"
  "    float f = smoothstep(u_fogrange.x, u_fogrange.y, v_depth) * u_fog.a;\n"
  "    c.rgb = u_blendadd > 0.0 ? c.rgb * (1.0 - f) : mix(c.rgb, u_fog.rgb, f);\n"
  "  }\n"
  /* additive and subtractive blending ignore alpha: transparent texels add nothing */
  "  if (u_solid > 0.0 && c.a > 0.01) c.a = max(c.a, u_solid);\n"
  /* rope bridge levels: near-white highlights toned down (the ice planks) */
  "  if (u_soft > 0.0) { float l = dot(c.rgb, vec3(0.3, 0.55, 0.15)); c.rgb -= max(l - 0.6, 0.0) * 0.6; }\n"
  /* rope bridge levels: the horizon picture fades into white at its sides and lower edge */
  "  if (u_soft > 0.0 && v_kind >= 2.0) {\n"
  "    vec2 q = (gl_FragCoord.xy - u_vp.xy) / u_vp.zw;\n"
  "    float e = 1.0 - smoothstep(0.1, 0.4, min(q.x, 1.0 - q.x));\n"
  "    float b = 1.0 - smoothstep(0.7, 0.95, q.y);\n"
  "    c.rgb = mix(c.rgb, vec3(1.0), max(e, b));\n"
  "  }\n"
  "  if (u_blendadd > 0.0) c.rgb *= c.a;\n"
  "  gl_FragColor = c;\n"
  "}\n";

static GLuint gl_prog = 0, gl_vbo = 0;
static GLint gl_u_scale, gl_u_offset, gl_u_tex, gl_u_texscale, gl_u_filter, gl_u_texsize;
static GLint gl_u_solid, gl_u_soft, gl_u_vp;
static GLint gl_u_up, gl_u_fog, gl_u_fogrange, gl_u_blendadd, gl_u_time, gl_u_water;
static gl_vertex gl_batch[GL_BATCH_MAX];
static int gl_batch_count = 0;

static GLuint GLCompileShader(GLenum type, const char *src) {
  GLuint shader;
  GLint ok;
  char log[512];

  shader = glCreateShader(type);
  glShaderSource(shader, 1, &src, 0);
  glCompileShader(shader);
  glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    glGetShaderInfoLog(shader, sizeof(log), 0, log);
    printf("Error compiling shader: %s\n", log);
  }
  return shader;
}

static void GLInitProgram() {
  GLuint vs, fs;
  GLint ok;
  char log[512];

  vs = GLCompileShader(GL_VERTEX_SHADER, vs_src);
  fs = GLCompileShader(GL_FRAGMENT_SHADER, fs_src);
  gl_prog = glCreateProgram();
  glAttachShader(gl_prog, vs);
  glAttachShader(gl_prog, fs);
  glBindAttribLocation(gl_prog, 0, "a_pos");
  glBindAttribLocation(gl_prog, 1, "a_color");
  glBindAttribLocation(gl_prog, 2, "a_uv");
  glBindAttribLocation(gl_prog, 3, "a_w");
  glBindAttribLocation(gl_prog, 4, "a_box");
  glBindAttribLocation(gl_prog, 5, "a_kind");
  glLinkProgram(gl_prog);
  glGetProgramiv(gl_prog, GL_LINK_STATUS, &ok);
  if (!ok) {
    glGetProgramInfoLog(gl_prog, sizeof(log), 0, log);
    printf("Error linking program: %s\n", log);
  }
  glUseProgram(gl_prog);
  gl_u_scale = glGetUniformLocation(gl_prog, "u_scale");
  gl_u_offset = glGetUniformLocation(gl_prog, "u_offset");
  gl_u_tex = glGetUniformLocation(gl_prog, "u_tex");
  gl_u_texscale = glGetUniformLocation(gl_prog, "u_texscale");
  gl_u_filter = glGetUniformLocation(gl_prog, "u_filter");
  gl_u_texsize = glGetUniformLocation(gl_prog, "u_texsize");
  gl_u_up = glGetUniformLocation(gl_prog, "u_up");
  gl_u_fog = glGetUniformLocation(gl_prog, "u_fog");
  gl_u_fogrange = glGetUniformLocation(gl_prog, "u_fogrange");
  gl_u_blendadd = glGetUniformLocation(gl_prog, "u_blendadd");
  gl_u_solid = glGetUniformLocation(gl_prog, "u_solid");
  gl_u_soft = glGetUniformLocation(gl_prog, "u_soft");
  gl_u_vp = glGetUniformLocation(gl_prog, "u_vp");
  gl_u_time = glGetUniformLocation(gl_prog, "u_time");
  gl_u_water = glGetUniformLocation(gl_prog, "u_water");
  glUniform1f(gl_u_up, 1.0f);
  glUniform4f(gl_u_fog, 0, 0, 0, 0);
  glUniform2f(gl_u_fogrange, 1e9f, 2e9f);
  glUniform1f(gl_u_filter, 0.0f);
  glUniform2f(gl_u_texsize, 256.0f, 128.0f);
  glUniform1i(gl_u_tex, 0);
  glUniform1f(gl_u_texscale, 0.0f);
  glGenBuffers(1, &gl_vbo);
  glBindBuffer(GL_ARRAY_BUFFER, gl_vbo);
  glBufferData(GL_ARRAY_BUFFER, sizeof(gl_batch), 0, GL_DYNAMIC_DRAW);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glEnableVertexAttribArray(2);
  glEnableVertexAttribArray(3);
  glEnableVertexAttribArray(4);
  glEnableVertexAttribArray(5);
  glVertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, sizeof(gl_vertex), (void*)offsetof(gl_vertex, kind));
  glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(gl_vertex), (void*)offsetof(gl_vertex, w));
  glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(gl_vertex), (void*)offsetof(gl_vertex, box));
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(gl_vertex), (void*)offsetof(gl_vertex, x));
  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(gl_vertex), (void*)offsetof(gl_vertex, r));
  glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(gl_vertex), (void*)offsetof(gl_vertex, u));
}

static void GLBatchFlush(GLenum mode) {
  if (gl_batch_count == 0) { return; }
  glBufferSubData(GL_ARRAY_BUFFER, 0, gl_batch_count*sizeof(gl_vertex), gl_batch);
  glDrawArrays(mode, 0, gl_batch_count);
  gl_batch_count = 0;
}

static inline void GLBatchVertex(float x, float y,
  float r, float g, float b, float a, float u, float v) {
  gl_vertex *vert;

  vert = &gl_batch[gl_batch_count++];
  vert->x = x; vert->y = y;
  vert->r = r; vert->g = g; vert->b = b; vert->a = a;
  vert->u = u; vert->v = v;
  vert->w = 1.0f;
  vert->box[0] = vert->box[1] = vert->box[2] = vert->box[3] = 0.0f;
  vert->kind = 0.0f;
}

/*
 * Frames are drawn into an offscreen target and copied to the canvas in one
 * go when they are complete.
 *
 * A frame is not drawn in one uninterrupted run: GLClear paints the
 * background, then GLUpdate waits for the frame time to elapse (yielding to
 * the browser) and only afterwards draws the primitives. The browser shows
 * whatever is on the canvas each time the code yields and then discards it,
 * so drawing straight to the canvas showed the background alone and then the
 * primitives on black, alternating: a constant flicker. Nothing reaches the
 * canvas now until GLPresent.
 */
static GLuint gl_fbo = 0, gl_fbo_tex = 0;
/* second target, for the frames interpolated between two game frames: the
   first one keeps the background of the coming frame meanwhile */
static GLuint gl_mid_fbo = 0, gl_mid_tex = 0;
static int gl_mid_w = 0, gl_mid_h = 0;
static int gl_fbo_w = 0, gl_fbo_h = 0;
static float gl_scale[2] = { 1, 1 }, gl_offset[2] = { 0, 0 };

static void GLSetProjection(float sx, float sy, float ox, float oy) {
  glUniform2f(gl_u_scale, sx, sy);
  glUniform2f(gl_u_offset, ox, oy);
}

/*
 * Render quality, set by the page (WebSetRender):
 *
 * web_res   internal resolution as a multiple of the original console's
 *           240 rows (1 = 240 rows, as on the console, up to 4 = 960), or
 *           0 to draw at the size of the canvas
 * web_aa    1 = antialiasing by supersampling: the frame is drawn at twice
 *           the internal resolution in each direction and averaged down
 *           when it is copied to the canvas, which smooths polygon edges
 */
static int web_res = 0;
static int web_aa = 1;
static int gl_max_size = 0;

static int gl_hd_pending = -1; /* textures to remake, upscaled (1) or not (0) */
EMSCRIPTEN_KEEPALIVE void WebSetEnhance(int flags) {
  int hd = (flags & ENH_HDTEX) != 0;
  enh_flags = flags;
  if (hd != gl_hd_textures) { gl_hd_pending = hd; }
}

EMSCRIPTEN_KEEPALIVE void WebSetRender(int res_percent, int antialiasing) {
  web_res = res_percent;
  web_aa = antialiasing;
}

/* program that copies the offscreen target to the canvas, averaging four
   samples spread over the area that one canvas pixel covers in the target.
   With u_fx it also adds the bloom (glow around bright areas) and a light
   color grade: a little more contrast and saturation and darker corners. */
static const char *present_fs_src =
  "precision mediump float;\n"
  "uniform sampler2D u_tex;\n"
  "uniform sampler2D u_bloom;\n"
  "uniform sampler2D u_rays;\n"
  "uniform vec2 u_spread;\n"
  "uniform float u_fx;\n"
  "uniform float u_raysk;\n"
  "uniform float u_dither;\n"
  "uniform vec3 u_tint;\n"
  "varying vec2 v_uv;\n"
  "float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }\n"
  "void main() {\n"
  "  vec4 c = texture2D(u_tex, v_uv + vec2(-u_spread.x, -u_spread.y))\n"
  "         + texture2D(u_tex, v_uv + vec2( u_spread.x, -u_spread.y))\n"
  "         + texture2D(u_tex, v_uv + vec2(-u_spread.x,  u_spread.y))\n"
  "         + texture2D(u_tex, v_uv + vec2( u_spread.x,  u_spread.y));\n"
  "  vec3 col = c.rgb * 0.25;\n"
  "  if (u_fx > 0.0) {\n"
  "    col += texture2D(u_bloom, v_uv).rgb * 0.45;\n"
  "    float l = dot(col, vec3(0.299, 0.587, 0.114));\n"
  "    col = mix(vec3(l), col, 1.12);\n"
  "    col = mix(col, col * col * (3.0 - 2.0 * col), 0.22);\n"
  "    vec2 d = v_uv - 0.5;\n"
  "    col *= 1.0 - 0.28 * dot(d, d);\n"
  "  }\n"
  "  if (u_raysk > 0.0) col += texture2D(u_rays, v_uv).rgb * u_raysk;\n"
  "  col *= u_tint;\n"
  /* dithering: a third of a step of noise hides the steps of 8-bit color */
  "  if (u_dither > 0.0) col += (hash(gl_FragCoord.xy) + hash(gl_FragCoord.yx + 0.37) - 1.0) / 255.0;\n"
  "  gl_FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
  "}\n";

/* bloom, step 1: the bright parts of the picture, at a quarter of its size */
static const char *bright_fs_src =
  "precision mediump float;\n"
  "uniform sampler2D u_tex;\n"
  "uniform vec2 u_spread;\n"
  "varying vec2 v_uv;\n"
  "void main() {\n"
  "  vec3 c = (texture2D(u_tex, v_uv + vec2(-u_spread.x, -u_spread.y)).rgb\n"
  "          + texture2D(u_tex, v_uv + vec2( u_spread.x, -u_spread.y)).rgb\n"
  "          + texture2D(u_tex, v_uv + vec2(-u_spread.x,  u_spread.y)).rgb\n"
  "          + texture2D(u_tex, v_uv + vec2( u_spread.x,  u_spread.y)).rgb) * 0.25;\n"
  "  float l = max(c.r, max(c.g, c.b));\n"
  "  gl_FragColor = vec4(c * smoothstep(0.6, 1.0, l), 1.0);\n"
  "}\n";

/* bloom, step 2: blurred in one direction (run twice, across and down) */
static const char *blur_fs_src =
  "precision mediump float;\n"
  "uniform sampler2D u_tex;\n"
  "uniform vec2 u_spread;\n"
  "varying vec2 v_uv;\n"
  "void main() {\n"
  "  vec3 c = texture2D(u_tex, v_uv).rgb * 0.227;\n"
  "  c += (texture2D(u_tex, v_uv + u_spread * 1.385).rgb\n"
  "      + texture2D(u_tex, v_uv - u_spread * 1.385).rgb) * 0.316;\n"
  "  c += (texture2D(u_tex, v_uv + u_spread * 3.231).rgb\n"
  "      + texture2D(u_tex, v_uv - u_spread * 3.231).rgb) * 0.070;\n"
  "  gl_FragColor = vec4(c, 1.0);\n"
  "}\n";

/* light shafts: the bright parts of the picture smeared toward a light
   above the top of the screen; only what comes from the upper part counts */
static const char *rays_fs_src =
  "precision mediump float;\n"
  "uniform sampler2D u_tex;\n"
  "varying vec2 v_uv;\n"
  "void main() {\n"
  "  vec2 light = vec2(0.5, 1.25);\n"
  "  vec2 d = (light - v_uv) / 24.0;\n"
  "  vec2 p = v_uv;\n"
  "  vec3 sum = vec3(0.0);\n"
  "  float w = 1.0;\n"
  "  for (int i = 0; i < 24; i++) {\n"
  "    p += d;\n"
  "    sum += texture2D(u_tex, p).rgb * w * smoothstep(0.45, 0.9, p.y);\n"
  "    w *= 0.93;\n"
  "  }\n"
  "  gl_FragColor = vec4(sum / 10.0, 1.0);\n"
  "}\n";

/* last step, at the size of the canvas: FXAA (edges that are still stepped
   are blended along their direction), then contrast-adaptive sharpening
   away from edges, then dithering */
static const char *final_fs_src =
  "precision mediump float;\n"
  "uniform sampler2D u_tex;\n"
  "uniform vec2 u_px;\n"
  "uniform float u_fxaa;\n"
  "uniform float u_sharp;\n"
  "uniform float u_dither;\n"
  "varying vec2 v_uv;\n"
  "float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }\n"
  "float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }\n"
  "vec3 tx(vec2 o) { return texture2D(u_tex, v_uv + o * u_px).rgb; }\n"
  "void main() {\n"
  "  vec3 m = tx(vec2(0.0));\n"
  "  vec3 nw = tx(vec2(-1.0, 1.0)), ne = tx(vec2(1.0, 1.0));\n"
  "  vec3 sw = tx(vec2(-1.0, -1.0)), se = tx(vec2(1.0, -1.0));\n"
  "  float lm = luma(m), lnw = luma(nw), lne = luma(ne), lsw = luma(sw), lse = luma(se);\n"
  "  float lmin = min(lm, min(min(lnw, lne), min(lsw, lse)));\n"
  "  float lmax = max(lm, max(max(lnw, lne), max(lsw, lse)));\n"
  "  vec3 col = m;\n"
  "  if (u_fxaa > 0.0 && lmax - lmin > max(0.04, lmax * 0.12)) {\n"
  "    vec2 dir = vec2(-((lnw + lne) - (lsw + lse)), (lnw + lsw) - (lne + lse));\n"
  "    float red = max((lnw + lne + lsw + lse) * 0.03125, 1.0 / 128.0);\n"
  "    float rcp = 1.0 / (min(abs(dir.x), abs(dir.y)) + red);\n"
  "    dir = clamp(dir * rcp, -8.0, 8.0);\n"
  "    vec3 a = 0.5 * (tx(dir * (1.0/3.0 - 0.5)) + tx(dir * (2.0/3.0 - 0.5)));\n"
  "    vec3 b = a * 0.5 + 0.25 * (tx(dir * -0.5) + tx(dir * 0.5));\n"
  "    float lb = luma(b);\n"
  "    col = (lb < lmin || lb > lmax) ? a : b;\n"
  "  }\n"
  "  if (u_sharp > 0.0) {\n"
  "    vec3 n = tx(vec2(0.0, 1.0)), s = tx(vec2(0.0, -1.0));\n"
  "    vec3 e = tx(vec2(1.0, 0.0)), w = tx(vec2(-1.0, 0.0));\n"
  "    vec3 mn = min(m, min(min(n, s), min(e, w)));\n"
  "    vec3 mx = max(m, max(max(n, s), max(e, w)));\n"
  "    vec3 amp = sqrt(clamp(min(mn, 1.0 - mx) / max(mx, 1e-4), 0.0, 1.0));\n"
  "    vec3 wt = -amp * 0.16 * u_sharp;\n"
  "    vec3 sharp = (col + wt * (n + s + e + w)) / (1.0 + 4.0 * wt);\n"
  "    float edge = smoothstep(0.08, 0.25, lmax - lmin);\n"
  "    col = mix(sharp, col, u_fxaa > 0.0 ? edge : 0.0);\n"
  "  }\n"
  "  if (u_dither > 0.0) col += (hash(gl_FragCoord.xy) + hash(gl_FragCoord.yx + 0.37) - 1.0) / 255.0;\n"
  "  gl_FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
  "}\n";

static GLuint gl_rays_prog = 0, gl_final_prog = 0;
static GLint gl_present_u_raysk, gl_present_u_dither, gl_present_u_tint;
static GLint gl_final_u_px, gl_final_u_fxaa, gl_final_u_sharp, gl_final_u_dither;
static GLuint gl_rays_fbo = 0, gl_rays_tex = 0, gl_out_fbo = 0, gl_out_tex = 0;
static int gl_rays_w = 0, gl_rays_h = 0, gl_out_w = 0, gl_out_h = 0;

static GLuint gl_present_prog = 0, gl_bright_prog = 0, gl_blur_prog = 0;
static GLint gl_present_u_spread, gl_present_u_fx, gl_bright_u_spread, gl_blur_u_spread;
static GLuint gl_bloom_fbo[2] = { 0, 0 }, gl_bloom_tex[2] = { 0, 0 };
static int gl_bloom_w = 0, gl_bloom_h = 0;

static GLuint GLMakeProgram(const char *fs_text, const char *name) {
  GLuint vs, fs, prog;
  GLint ok;
  char log[512];

  vs = GLCompileShader(GL_VERTEX_SHADER, vs_src);
  fs = GLCompileShader(GL_FRAGMENT_SHADER, fs_text);
  prog = glCreateProgram();
  glAttachShader(prog, vs);
  glAttachShader(prog, fs);
  glBindAttribLocation(prog, 0, "a_pos");
  glBindAttribLocation(prog, 1, "a_color");
  glBindAttribLocation(prog, 2, "a_uv");
  glBindAttribLocation(prog, 3, "a_w");
  glBindAttribLocation(prog, 4, "a_box");
  glBindAttribLocation(prog, 5, "a_kind");
  glLinkProgram(prog);
  glGetProgramiv(prog, GL_LINK_STATUS, &ok);
  if (!ok) {
    glGetProgramInfoLog(prog, sizeof(log), 0, log);
    printf("Error linking %s program: %s\n", name, log);
  }
  glUseProgram(prog);
  glUniform1i(glGetUniformLocation(prog, "u_tex"), 0);
  glUniform2f(glGetUniformLocation(prog, "u_scale"), 1, 1);
  glUniform2f(glGetUniformLocation(prog, "u_offset"), 0, 0);
  return prog;
}

static void GLInitPresentProgram() {
  gl_present_prog = GLMakeProgram(present_fs_src, "present");
  glUniform1i(glGetUniformLocation(gl_present_prog, "u_bloom"), 1);
  gl_present_u_spread = glGetUniformLocation(gl_present_prog, "u_spread");
  gl_present_u_fx = glGetUniformLocation(gl_present_prog, "u_fx");
  glUniform1i(glGetUniformLocation(gl_present_prog, "u_rays"), 2);
  gl_present_u_raysk = glGetUniformLocation(gl_present_prog, "u_raysk");
  gl_present_u_dither = glGetUniformLocation(gl_present_prog, "u_dither");
  gl_present_u_tint = glGetUniformLocation(gl_present_prog, "u_tint");
  glUniform3f(gl_present_u_tint, 1, 1, 1);
  gl_rays_prog = GLMakeProgram(rays_fs_src, "rays");
  gl_final_prog = GLMakeProgram(final_fs_src, "final");
  gl_final_u_px = glGetUniformLocation(gl_final_prog, "u_px");
  gl_final_u_fxaa = glGetUniformLocation(gl_final_prog, "u_fxaa");
  gl_final_u_sharp = glGetUniformLocation(gl_final_prog, "u_sharp");
  gl_final_u_dither = glGetUniformLocation(gl_final_prog, "u_dither");
  gl_bright_prog = GLMakeProgram(bright_fs_src, "bloom");
  gl_bright_u_spread = glGetUniformLocation(gl_bright_prog, "u_spread");
  gl_blur_prog = GLMakeProgram(blur_fs_src, "blur");
  gl_blur_u_spread = glGetUniformLocation(gl_blur_prog, "u_spread");
  glUseProgram(gl_prog);
}

/* a full screen quad for the copy programs */
static void GLFullQuad() {
  GLBatchVertex(-1, -1, 1, 1, 1, 1, 0, 0);
  GLBatchVertex( 1, -1, 1, 1, 1, 1, 1, 0);
  GLBatchVertex( 1,  1, 1, 1, 1, 1, 1, 1);
  GLBatchVertex(-1, -1, 1, 1, 1, 1, 0, 0);
  GLBatchVertex( 1,  1, 1, 1, 1, 1, 1, 1);
  GLBatchVertex(-1,  1, 1, 1, 1, 1, 0, 1);
  GLBatchFlush(GL_TRIANGLES);
}

static void GLMakeTarget(GLuint *fbo, GLuint *tex, int w, int h, GLenum filter) {
  if (!*fbo) {
    glGenFramebuffers(1, fbo);
    glGenTextures(1, tex);
  }
  glBindTexture(GL_TEXTURE_2D, *tex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
  glBindTexture(GL_TEXTURE_2D, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
}

/* the bloom of the picture in texture tex (w x h) into gl_bloom_tex[0] */
static void GLBloom(GLuint tex, int w, int h) {
  int bw, bh;

  bw = w/4; bh = h/4;
  if (bw > 480) { bh = (bh*480)/bw; bw = 480; }
  if (bw < 8) { bw = 8; }
  if (bh < 8) { bh = 8; }
  if (bw != gl_bloom_w || bh != gl_bloom_h) {
    GLMakeTarget(&gl_bloom_fbo[0], &gl_bloom_tex[0], bw, bh, GL_LINEAR);
    GLMakeTarget(&gl_bloom_fbo[1], &gl_bloom_tex[1], bw, bh, GL_LINEAR);
    gl_bloom_w = bw; gl_bloom_h = bh;
  }
  glViewport(0, 0, bw, bh);
  glActiveTexture(GL_TEXTURE0);
  /* bright parts, shrunk */
  glBindFramebuffer(GL_FRAMEBUFFER, gl_bloom_fbo[0]);
  glUseProgram(gl_bright_prog);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glUniform2f(gl_bright_u_spread, 1.0f/w, 1.0f/h);
  GLFullQuad();
  /* blurred across, then down */
  glUseProgram(gl_blur_prog);
  glBindFramebuffer(GL_FRAMEBUFFER, gl_bloom_fbo[1]);
  glBindTexture(GL_TEXTURE_2D, gl_bloom_tex[0]);
  glUniform2f(gl_blur_u_spread, 1.0f/bw, 0);
  GLFullQuad();
  glBindFramebuffer(GL_FRAMEBUFFER, gl_bloom_fbo[0]);
  glBindTexture(GL_TEXTURE_2D, gl_bloom_tex[1]);
  glUniform2f(gl_blur_u_spread, 0, 1.0f/bh);
  GLFullQuad();
  glBindTexture(GL_TEXTURE_2D, 0);
}

/* size of the offscreen target for a canvas of cw x ch pixels */
static void GLTargetSize(int cw, int ch, int *tw, int *th) {
  float w, h, fit;

  if (!gl_max_size) {
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &gl_max_size);
    if (gl_max_size > 8192) { gl_max_size = 8192; }
    if (gl_max_size < 256) { gl_max_size = 256; }
  }
  if (web_res <= 0) { /* the size of the canvas */
    w = cw;
    h = ch;
  }
  else { /* a multiple of 240 rows, in the shape of the canvas */
    h = 240.0f * web_res;
    w = (h * cw) / ch;
  }
  if (web_aa) { w *= 2; h *= 2; }
  fit = 1;
  if (w > gl_max_size) { fit = gl_max_size / w; }
  if (h*fit > gl_max_size) { fit = gl_max_size / h; }
  *tw = (int)(w*fit + 0.5f);
  *th = (int)(h*fit + 0.5f);
  if (*tw < 16) { *tw = 16; }
  if (*th < 16) { *th = 16; }
}

/* binds the offscreen target, resizing it when the page resized the canvas
   (device pixel ratio, rotations, fullscreen, debug panel) or the render
   quality changed */
static void GLBindTarget() {
  int cw, ch, tw, th;

  if (emscripten_get_canvas_element_size("#canvas", &cw, &ch) != EMSCRIPTEN_RESULT_SUCCESS
   || cw <= 0 || ch <= 0) {
    cw = 1024;
    ch = 768;
  }
  GLTargetSize(cw, ch, &tw, &th);
  if (!gl_fbo) {
    glGenFramebuffers(1, &gl_fbo);
    glGenTextures(1, &gl_fbo_tex);
    GLInitPresentProgram();
  }
  glBindFramebuffer(GL_FRAMEBUFFER, gl_fbo);
  if (tw != gl_fbo_w || th != gl_fbo_h) {
    glBindTexture(GL_TEXTURE_2D, gl_fbo_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gl_fbo_tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
      printf("Error: offscreen render target is incomplete (%dx%d)\n", tw, th);
    gl_fbo_w = tw;
    gl_fbo_h = th;
    web_debug[14] = tw;
    web_debug[15] = th;
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
  }
  glViewport(0, 0, gl_fbo_w, gl_fbo_h);
}

/* copies a finished frame (texture tex, the size of the offscreen target)
   to the canvas, through the post-processing steps that are on:
   bloom (and light shafts) -> composite with grading, tint and dithering
   -> [at canvas size: FXAA and sharpening] */
static void GLPresentTex(GLuint tex) {
  float rx, ry;
  int cw, ch, filter, fx, rays, final, tint, dither;

  if (!gl_fbo) { return; }
  if (emscripten_get_canvas_element_size("#canvas", &cw, &ch) != EMSCRIPTEN_RESULT_SUCCESS
   || cw <= 0 || ch <= 0) {
    cw = gl_fbo_w;
    ch = gl_fbo_h;
  }
  glDisable(GL_BLEND);
  fx = (enh_flags & ENH_POSTFX) != 0;
  rays = (enh_flags & ENH_RAYS) && gl_fog_rgb[0] + gl_fog_rgb[1] + gl_fog_rgb[2] > 0.6f;
  final = (enh_flags & (ENH_FXAA | ENH_SHARPEN)) != 0;
  tint = (enh_flags & ENH_TINT) != 0;
  dither = (enh_flags & ENH_DITHER) != 0;
  if (fx || rays) { GLBloom(tex, gl_fbo_w, gl_fbo_h); }
  if (rays) {
    if (gl_rays_w != gl_bloom_w || gl_rays_h != gl_bloom_h) {
      GLMakeTarget(&gl_rays_fbo, &gl_rays_tex, gl_bloom_w, gl_bloom_h, GL_LINEAR);
      gl_rays_w = gl_bloom_w; gl_rays_h = gl_bloom_h;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, gl_rays_fbo);
    glViewport(0, 0, gl_bloom_w, gl_bloom_h);
    glUseProgram(gl_rays_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, gl_bloom_tex[0]);
    GLFullQuad();
  }
  if (final && (gl_out_w != cw || gl_out_h != ch)) {
    GLMakeTarget(&gl_out_fbo, &gl_out_tex, cw, ch, GL_NEAREST);
    gl_out_w = cw; gl_out_h = ch;
  }
  /* target pixels per canvas pixel */
  rx = (float)gl_fbo_w / cw;
  ry = (float)gl_fbo_h / ch;
  glBindFramebuffer(GL_FRAMEBUFFER, final ? gl_out_fbo : 0);
  glViewport(0, 0, cw, ch);
  glUseProgram(gl_present_prog);
  glUniform1f(gl_present_u_fx, fx ? 1.0f : 0.0f);
  glUniform1f(gl_present_u_raysk, rays ? 0.22f : 0.0f);
  glUniform1f(gl_present_u_dither, (dither && !final) ? 1.0f : 0.0f);
  if (tint) { glUniform3f(gl_present_u_tint, gl_tint[0], gl_tint[1], gl_tint[2]); }
  else { glUniform3f(gl_present_u_tint, 1, 1, 1); }
  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, rays ? gl_rays_tex : 0);
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, fx ? gl_bloom_tex[0] : 0);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex);
  /* a low resolution frame without antialiasing keeps its hard pixels */
  filter = (!web_aa && rx < 1.0f) ? GL_NEAREST : GL_LINEAR;
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
  /* When shrinking, each of the four samples is itself a bilinear average of
     2x2 target pixels; a quarter of the ratio apart they cover the whole
     footprint of the canvas pixel. No spread when not shrinking. */
  glUniform2f(gl_present_u_spread,
    rx > 1.0f ? (rx*0.25f)/gl_fbo_w : 0.0f,
    ry > 1.0f ? (ry*0.25f)/gl_fbo_h : 0.0f);
  GLFullQuad();
  if (final) {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glUseProgram(gl_final_prog);
    glBindTexture(GL_TEXTURE_2D, gl_out_tex);
    glUniform2f(gl_final_u_px, 1.0f/cw, 1.0f/ch);
    glUniform1f(gl_final_u_fxaa, (enh_flags & ENH_FXAA) ? 1.0f : 0.0f);
    glUniform1f(gl_final_u_sharp, (enh_flags & ENH_SHARPEN) ? 1.0f : 0.0f);
    glUniform1f(gl_final_u_dither, dither ? 1.0f : 0.0f);
    GLFullQuad();
  }
  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, 0);
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, 0);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, 0);
  glUseProgram(gl_prog);
}

static void GLPresent() {
  GLPresentTex(gl_fbo_tex);
}

/*
 * Credit line drawn inside the picture, at the bottom right of the 4:3 frame,
 * while the title menu is on screen. The page renders the text into an
 * RGBA image (WebSetCredit); it is drawn with the frame, under the fades,
 * and scales with it like everything else the game draws.
 */
static uint8_t *web_credit = 0;
static int web_credit_w = 0, web_credit_h = 0, web_credit_dirty = 0, web_credit_tex = 0;
extern int WebTitleState();

EMSCRIPTEN_KEEPALIVE void WebSetCredit(uint8_t *rgba, int w, int h) {
  free(web_credit);
  web_credit = 0;
  web_credit_w = web_credit_h = 0;
  if (rgba && w > 0 && h > 0) {
    web_credit = malloc(w*h*4);
    memcpy(web_credit, rgba, w*h*4);
    web_credit_w = w;
    web_credit_h = h;
  }
  web_credit_dirty = 1;
}

static void GLDrawQuad(quad *q, int r, int g, int b, int a);
extern int image_texid;

/* Every GL object id the engine keeps in the heap. A save state load brings
   the ids of the session that saved it, which may not match the objects of
   this GL context (they are made in a different order, e.g. the offscreen
   target is made lazily): the page reads them before a load and writes them
   back after it (WebWaitFrame). */
EMSCRIPTEN_KEEPALIVE int WebGLIds(int32_t *buf, int set) {
  int32_t *v[] = { (int32_t*)&gl_prog, (int32_t*)&gl_vbo, &gl_u_scale, &gl_u_offset, &gl_u_tex, &gl_u_texscale,
    (int32_t*)&gl_fbo, (int32_t*)&gl_fbo_tex, &gl_fbo_w, &gl_fbo_h, (int32_t*)&gl_present_prog,
    &gl_present_u_spread, &web_credit_tex, &image_texid, &gl_max_size,
    &gl_u_filter, &gl_u_texsize, (int32_t*)&gl_bright_prog, (int32_t*)&gl_blur_prog, &gl_present_u_fx,
    &gl_bright_u_spread, &gl_blur_u_spread, (int32_t*)&gl_bloom_fbo[0], (int32_t*)&gl_bloom_fbo[1],
    (int32_t*)&gl_bloom_tex[0], (int32_t*)&gl_bloom_tex[1], &gl_bloom_w, &gl_bloom_h,
    (int32_t*)&gl_mid_fbo, (int32_t*)&gl_mid_tex, &gl_mid_w, &gl_mid_h,
    &gl_u_up, &gl_u_fog, &gl_u_fogrange, &gl_u_blendadd, &gl_u_solid, &gl_u_soft, &gl_u_vp, &gl_u_time, &gl_u_water,
    (int32_t*)&gl_rays_prog, (int32_t*)&gl_final_prog, &gl_present_u_raysk, &gl_present_u_dither,
    &gl_present_u_tint, &gl_final_u_px, &gl_final_u_fxaa, &gl_final_u_sharp, &gl_final_u_dither,
    (int32_t*)&gl_rays_fbo, (int32_t*)&gl_rays_tex, (int32_t*)&gl_out_fbo, (int32_t*)&gl_out_tex,
    &gl_rays_w, &gl_rays_h, &gl_out_w, &gl_out_h };
  int i, n = sizeof(v)/sizeof(v[0]);
  for (i=0;i<n;i++) { if (set) { *v[i] = buf[i]; } else { buf[i] = *v[i]; } }
  if (set) { web_credit_dirty = 1; }
  return n + TexturesGLIds(buf + n, set);
}

static void WebDrawCredit() {
  quad q;
  float h, w;

  if (web_credit_dirty) {
    if (web_credit_tex) { GLDeleteTexture(web_credit_tex); web_credit_tex = 0; }
    if (web_credit) {
      dim2 d;
      d.w = web_credit_w; d.h = web_credit_h;
      web_credit_tex = GLCreateTexture(d, web_credit);
      glBindTexture(GL_TEXTURE_2D, web_credit_tex);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      glBindTexture(GL_TEXTURE_2D, 0);
    }
    web_credit_dirty = 0;
  }
  if (!web_credit_tex || WebTitleState() != 5) { return; }
  /* 7 of the 240 rows high; right edge 6 units inside the 4:3 picture,
     bottom 4 units above the 12 row border */
  h = 7;
  w = h * web_credit_w / web_credit_h;
  q.p[0].x = q.p[3].x = (int)(256 - 6 - w);
  q.p[1].x = q.p[2].x = 256 - 6;
  q.p[0].y = q.p[1].y = (int)(108 - 4 - h);
  q.p[2].y = q.p[3].y = 108 - 4;
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, web_credit_tex);
  glUniform1f(gl_u_texscale, 1.0f);
  GLDrawQuad(&q, 255, 255, 255, 255);
  glUniform1f(gl_u_texscale, 0.0f);
  glBindTexture(GL_TEXTURE_2D, 0);
  glDisable(GL_BLEND);
}

extern rect2 screen;
static int web_wide = 1;

/* 1 = show more of the scene at the sides when the canvas is wider than 4:3;
   0 = always the original 4:3 view. Set by the page. */
EMSCRIPTEN_KEEPALIVE void WebSetWide(int wide) {
  web_wide = wide;
}

/*
 * Sets the visible part of the scene from the shape of the canvas.
 *
 * The game draws in screen units: 512x240 for a 4:3 picture, centered on
 * (0,0). A wider canvas keeps the height and shows more units to the left
 * and right; nothing is stretched. The projection of the 3D scene is not
 * changed, so the 4:3 picture stays where it was, in the middle.
 */
static void GLUpdateScreen() {
  int w;

  w = 512;
  if (web_wide && gl_fbo_h > 0) {
    w = (int)((512.0f * gl_fbo_w * 3.0f) / (gl_fbo_h * 4.0f) + 0.5f);
    w &= ~1;
    if (w < 512) { w = 512; }
    if (w > 1280) { w = 1280; }
  }
  screen.w = w;
  screen.x = -(w/2);
}

/* draw a quad with vertices in fan order; uvs are those used by GLDrawImage */
static void GLDrawQuad(quad *q, int r, int g, int b, int a) {
  static const int idxs[6] = { 0, 1, 2, 0, 2, 3 };
  int i, idx;

  for (i=0;i<6;i++) {
    idx = idxs[i];
    GLBatchVertex(q->p[idx].x, -q->p[idx].y,
      r/255.0f, g/255.0f, b/255.0f, a/255.0f,
      (idx%3)?1.0f:0.0f, (idx/2)?1.0f:0.0f);
  }
  GLBatchFlush(GL_TRIANGLES);
}
#endif /* C1_GLES2 */

gl_context context = { 0 };
gl_callbacks callbacks = { 0 };
rect2 screen = { .x = -256, .y = -120, .w = 512, .h = 240 };
prim_struct prim_links[2048];
int image_texid = 0;

extern ns_struct ns;
extern entry *cur_zone;
extern int paused;
extern int draw_count;
extern int rcnt_stopped;
extern uint32_t ticks_elapsed;
extern rgb8 vram_fill_color, next_vram_fill_color;
extern pbak_frame *cur_pbak_frame;

#ifdef CFLAGS_GUI
void GLInitGui() {
  GuiInit();
  ImGui_ImplOpenGL2_Init();
}

void GLKillGui() {
  ImGui_ImplOpenGL2_Shutdown();
}
#endif

int textures_inited=0;
/* gl */
int GLInit(gl_callbacks *_callbacks) {
  

  callbacks = *_callbacks;
#ifdef CFLAGS_GUI
  GLInitGui();
#endif
#ifdef C1_GLES2
  GLInitProgram();
  GLBindTarget();
#endif
  TexturesInit(GL_TEX_CALLBACKS);
  textures_inited=1;
  screen.x = -256;
  screen.y = -120;
  screen.w = 512;
  screen.h = 240;
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  return SUCCESS;
}

int GLKill() {
  if (context.prims_head) {
    free(context.prims_head);
    context.prims_head = 0;
  }
  TexturesKill();
  textures_inited=0;
  if (image_texid) {
    GLDeleteTexture(image_texid);
    image_texid = 0;
  }
#ifdef CFLAGS_GUI
  // GLKillGui(); /* removed for now */
#endif
  return SUCCESS;
}

int GLSetupPrims() {
  if (!textures_inited) {
    TexturesInit(GL_TEX_CALLBACKS);
    textures_inited=1;
  }
  if (!context.prims_head) // not in orig
    context.prims_head = calloc(1,0x800000);
  GLResetPrims(&context);
  return SUCCESS;
}

void GLResetPrims(gl_context *gc) {
  gc->prims_tail = gc->prims_head;
  GLResetOT(gc->ot, 2048);
}

void GLDrawRect(int x, int y, int w, int h, int r, int g, int b) {
  quad q;
  int i;
  q.p[0].x =   x; q.p[0].y =   y;
  q.p[1].x = x+w; q.p[1].y =   y;
  q.p[3].x =   x; q.p[2].y = y+h;
  q.p[2].x = x+w; q.p[3].y = y+h;
#ifdef C1_GLES2
  /* coordinates are relative to the top left of the original 512x240
     screen; a rect that spans its width is a band across the whole view,
     which can be wider (see GLUpdateScreen) */
  if (x == 0 && w == 512) {
    q.p[0].x = q.p[3].x = (screen.x + 256);
    q.p[1].x = q.p[2].x = (screen.x + 256) + screen.w;
  }
  for (i=0;i<4;i++) {
    q.p[i].x += -256;
    q.p[i].y += -120;
  }
  GLDrawQuad(&q, r, g, b, 255);
  (void)i;
  return;
#endif
  for (i=0;i<4;i++) {
    q.p[i].x += screen.x;
    q.p[i].y += screen.y;
  }
#ifdef C1_GLES2
  GLDrawQuad(&q, r, g, b, 255);
#else
  glColor4ub(r, g, b, 255);
  glBegin(GL_QUADS);
  for (i=0;i<4;i++)
    glVertex3i(q.p[i].x, -q.p[i].y, -1);
  glEnd();
  glColor4ub(255, 255, 255, 255);
#endif
}

void GLDrawOverlay(int brightness) {
  quad q;
  int i, adj[16];
  adj[0] = 12; adj[1] = 25; adj[2] = 38; adj[3] = 51;
  adj[4] = 64; adj[5] = 77; adj[6] = 91; adj[7] =105;
  adj[8] =120; adj[9] =135; adj[10]=151; adj[11]=167;
  adj[12]=185; adj[13]=203; adj[14]=225; adj[15]=255;
  if (brightness) {
    brightness = limit(brightness>>4,1,16)-1;
    brightness = adj[brightness];
    q.p[0].x = -256; q.p[0].y = -120;
    q.p[1].x =  256; q.p[1].y = -120;
    q.p[3].x = -256; q.p[2].y =  120;
    q.p[2].x =  256; q.p[3].y =  120;
    glEnable(GL_BLEND);
#ifdef C1_GLES2
    (void)i;
    q.p[0].x = q.p[3].x = screen.x;
    q.p[1].x = q.p[2].x = screen.x + screen.w;
    GLDrawQuad(&q, 0, 0, 0, brightness);
    glDisable(GL_BLEND);
#else
    glColor4ub(0, 0, 0, brightness);
    glBegin(GL_QUADS);
    for (i=0;i<4;i++)
      glVertex3i(q.p[i].x, -q.p[i].y, -1);
    glEnd();
    glDisable(GL_BLEND);
    glColor4ub(255, 255, 255, 255);
#endif
  }
}

/* last picture drawn (loading screens): drawn once, then kept on screen by
   skipping draws, so a save state taken meanwhile must draw it again */
static dim2 web_image_dim;
static uint8_t *web_image_buf = 0;
static pnt2 web_image_loc;
static int web_image_has_loc = 0;
void GLDrawImage(dim2 *dim, uint8_t *buf, pnt2 *loc);
static void WebRedrawImage() {
  if (!web_image_buf || ns.draw_skip_counter <= 0) { return; }
#ifdef C1_GLES2
  glBindFramebuffer(GL_FRAMEBUFFER, gl_fbo);
  glViewport(0, 0, gl_fbo_w, gl_fbo_h);
#endif
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  GLDrawImage(&web_image_dim, web_image_buf, web_image_has_loc ? &web_image_loc : 0);
}

static int web_image_frame = 0; /* a picture was drawn in this frame */
void GLDrawImage(dim2 *dim, uint8_t *buf, pnt2 *loc) {
  web_image_frame = 1;
  web_image_dim = *dim; web_image_buf = buf;
  web_image_has_loc = loc != 0;
  if (loc) { web_image_loc = *loc; }
  quad q;
  rect2 rect;
  pnt2 _loc;
  int i;

  rect.x=0;rect.y=0;
  rect.dim = *dim;
  if (image_texid)
    GLDeleteTexture(image_texid);
  image_texid = GLCreateTexture(rect.dim, buf);
  q.p[0].x =      0; q.p[0].y =      0;
  q.p[1].x = dim->w; q.p[1].y =      0;
  q.p[3].x =      0; q.p[2].y = dim->h;
  q.p[2].x = dim->w; q.p[3].y = dim->h;
  if (!loc) {
    loc = &_loc;
    loc->x = (int32_t)-dim->w/2; /* centered */
    loc->y = (int32_t)-dim->h/2;
  }
  for (i=0;i<4;i++) {
    q.p[i].x += loc->x;
    q.p[i].y += loc->y;
  }
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, image_texid);
#ifdef C1_GLES2
  glUniform1f(gl_u_texscale, 1.0f);
  GLDrawQuad(&q, 255, 255, 255, 255);
  glUniform1f(gl_u_texscale, 0.0f);
#else
  glEnable(GL_TEXTURE_2D);
  glBegin(GL_QUADS);
  glColor4ub(255, 255, 255, 255);
  for (i=0;i<4;i++) {
    glTexCoord2f((i%3)?1.0:0, (i/2)?1.0:0);
    glVertex3i(q.p[i].x, -q.p[i].y, -1);
  }
  glEnd();
  glDisable(GL_TEXTURE_2D);
#endif
  glBindTexture(GL_TEXTURE_2D, 0);
}

#ifdef C1_GLES2
/* the exact vertices of each triangle (enh.c), in step with the converted
   triangles; gl_ext_alpha is where an interpolated frame lies between the
   previous game frame (0) and the current one (1) */
typedef struct {
  enh_vert v[3];
  int found; /* bit i: vertex i has its exact values */
} gl_tri_ext;
static gl_tri_ext *gl_ext = 0;
static int gl_ext_cap = 0;
static float gl_ext_alpha = 1.0f;
static int gl_ext_on = 0; /* the triangles drawn are the converted ones */

/* vertex position of an enhanced triangle; returns 0 when its plain
   (rounded, flat) vertices have to be used */
static int GLTriVerts(poly3i *poly, gl_tri_ext *e, float *xs, float *ys, float *ws) {
  float a, dx, dy;
  int i, interp;

  if (!e || e->found != 7 || !(enh_flags & (ENH_PERSP|ENH_SUBPIXEL|ENH_INTERP))) { return 0; }
  a = gl_ext_alpha;
  interp = a < 1.0f && (enh_flags & ENH_INTERP);
  for (i=0;i<3;i++) {
    if (!e->v[i].has_prev) { interp = 0; break; }
    dx = e->v[i].x - e->v[i].px; dy = e->v[i].y - e->v[i].py;
    /* a jump (camera cut, respawn) is not a motion to smooth */
    if (dx*dx + dy*dy > 64.0f*64.0f) { interp = 0; break; }
  }
  for (i=0;i<3;i++) {
    if (enh_flags & (ENH_SUBPIXEL|ENH_INTERP)) {
      xs[i] = interp ? e->v[i].px + (e->v[i].x - e->v[i].px)*a : e->v[i].x;
      ys[i] = interp ? e->v[i].py + (e->v[i].y - e->v[i].py)*a : e->v[i].y;
      if (!(enh_flags & ENH_SUBPIXEL) && !interp) { xs[i] = poly->verts[i].x; ys[i] = -poly->verts[i].y; }
      ys[i] = -ys[i];
    }
    else { xs[i] = poly->verts[i].x; ys[i] = poly->verts[i].y; }
    ws[i] = 1.0f;
    if (enh_flags & ENH_PERSP) {
      ws[i] = interp ? e->v[i].pw + (e->v[i].w - e->v[i].pw)*a : e->v[i].w;
      if (ws[i] < 1.0f) { ws[i] = 1.0f; }
      ws[i] *= (1.0f/256.0f);
    }
  }
  return 1;
}

/* Haze color and range, the per-level tint and the time, from the zone.
   The haze takes the color of the sky (the top fill color) where the level
   has one, else the zone's far color. Zones that already have the game's
   own fog, or are dark, get no extra haze. */
extern int web_nofog;
extern ns_struct ns;
static void GLSetSceneUniforms() {
  zone_header *header;
  float range, mx, amount;
  rgb8 c;

  web_nofog = ns.ldat && (ns.ldat->lid == LID_ROADTONOWHERE || ns.ldat->lid == LID_THEHIGHROAD);
  if (!cur_zone) { return; }
  header = (zone_header*)cur_zone->items[0];
  if (cur_display_flags & 0x2000) { c = vram_fill_color; }
  else { c = header->far_color; }
  gl_fog_rgb[0] = c.r/255.0f; gl_fog_rgb[1] = c.g/255.0f; gl_fog_rgb[2] = c.b/255.0f;
  range = (float)(header->visibility_depth >> 8);
  if (range <= 0) { range = 12000.0f; }
  amount = 0.4f;
  if (header->flags & (ZONE_FLAG_FOG | ZONE_FLAG_DARK2 | ZONE_FLAG_LIGHTNING)) { amount = 0; }
  if (!(enh_flags & ENH_FOG) || !(enh_flags & ENH_PERSP) || web_nofog) { amount = 0; }
  glUniform4f(gl_u_fog, gl_fog_rgb[0], gl_fog_rgb[1], gl_fog_rgb[2], amount);
  glUniform2f(gl_u_fogrange, range*0.4f, range*1.05f);
  glUniform1f(gl_u_time, (float)(emscripten_get_now() / 1000.0));
  glUniform1f(gl_u_water, (enh_flags & ENH_WATER) ? 1.0f : 0.0f);
  /* tint: a touch of the sky color; dark places a little colder */
  mx = gl_fog_rgb[0]; if (gl_fog_rgb[1] > mx) { mx = gl_fog_rgb[1]; } if (gl_fog_rgb[2] > mx) { mx = gl_fog_rgb[2]; }
  if (header->flags & (ZONE_FLAG_DARK2 | ZONE_FLAG_LIGHTNING | ZONE_FLAG_FOG) || mx < 0.15f) {
    gl_tint[0] = 0.94f; gl_tint[1] = 0.98f; gl_tint[2] = 1.07f;
  }
  else {
    gl_tint[0] = 0.92f + 0.08f*gl_fog_rgb[0]/mx + 0.03f;
    gl_tint[1] = 0.92f + 0.08f*gl_fog_rgb[1]/mx + 0.03f;
    gl_tint[2] = 0.92f + 0.08f*gl_fog_rgb[2]/mx + 0.03f;
  }
}

void GLDrawPrims(void *data, int count) {
  static const int line_idxs[6] = { 0, 1, 1, 2, 2, 0 };
  poly3i *poly;
  GLenum mode, poly_mode;
  int i, ii, idx, texid, flags, vert_count;

  texid = -1;
  flags = 3;
  mode = GL_TRIANGLES;
  poly = (poly3i*)data;
  glActiveTexture(GL_TEXTURE0);
  glUniform1f(gl_u_texscale, 0.0f);
  glUniform1f(gl_u_filter, (enh_flags & ENH_FILTER) ? 1.0f : 0.0f);
  glUniform1f(gl_u_blendadd, 0.0f);
  GLSetSceneUniforms();
  glUniform1f(gl_u_soft, web_nofog ? 1.0f : 0.0f); /* the first primitives are opaque */
  { GLint vp[4]; glGetIntegerv(GL_VIEWPORT, vp); glUniform4f(gl_u_vp, (float)vp[0], (float)vp[1], (float)vp[2], (float)vp[3]); }
  glEnable(GL_BLEND);
  for (i=0;i<count;i++,poly++) {
    float xs[3], ys[3], ws[3], box[4];
    int exact;
    /* The console's GPU does not draw a primitive that is more than 1023
       units wide or 511 high. The game relies on that: geometry right in
       front of the camera, which projects to enormous triangles, simply
       disappears there instead of covering the picture. */
    if (max3(poly->verts[0].x, poly->verts[1].x, poly->verts[2].x)
      - min(min(poly->verts[0].x, poly->verts[1].x), poly->verts[2].x) > 1023
     || max3(poly->verts[0].y, poly->verts[1].y, poly->verts[2].y)
      - min(min(poly->verts[0].y, poly->verts[1].y), poly->verts[2].y) > 511)
      continue;
    /* rope bridge levels: the screen-wide mist layers are left out */
    if (web_nofog && (poly->flags & 3) == 1
     && max3(poly->verts[0].x, poly->verts[1].x, poly->verts[2].x)
      - min(min(poly->verts[0].x, poly->verts[1].x), poly->verts[2].x) > 300)
      continue;
    poly_mode = poly->type == 3 ? GL_LINES : GL_TRIANGLES; /* type 3 = wireframe */
    vert_count = poly->type == 3 ? 6 : 3;
    if (poly->flags != flags || poly->texid != texid || poly_mode != mode
     || gl_batch_count + vert_count > GL_BATCH_MAX)
      GLBatchFlush(mode);
    mode = poly_mode;
    /* the low two bits are the blending; above them, marks (soft.c) */
    if ((poly->flags & 3) != (flags & 3)) {
      if ((poly->flags & 3) == 2) { glBlendEquation(GL_FUNC_REVERSE_SUBTRACT); }
      else if ((flags & 3) == 2)  { glBlendEquation(GL_FUNC_ADD); }
      switch (poly->flags & 3) {
      case 0:
      case 3:
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        break;
      case 1:
        glBlendFunc(GL_ONE, GL_ONE);
        break;
      case 2:
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_COLOR);
        break;
      }
      glUniform1f(gl_u_blendadd, ((poly->flags & 3) == 1 || (poly->flags & 3) == 2) ? 1.0f : 0.0f);
      /* rope bridge levels: the see-through ice planks let the white background
         wash them out; they are drawn mostly solid */
      glUniform1f(gl_u_solid, (web_nofog && (poly->flags & 3) == 0) ? 0.85f : 0.0f);
      glUniform1f(gl_u_soft, (web_nofog && ((poly->flags & 3) == 0 || (poly->flags & 3) == 3)) ? 1.0f : 0.0f);
    }
    flags = poly->flags;
    if (poly->texid != texid) {
      if (poly->texid == -1) { glUniform1f(gl_u_texscale, 0.0f); }
      else {
        if (texid == -1) { glUniform1f(gl_u_texscale, 2.0f); }
        glBindTexture(GL_TEXTURE_2D, poly->texid);
        if (poly->texid > 0 && poly->texid < GL_TEX_DIMS && gl_tex_dims[poly->texid][0]) {
          glUniform2f(gl_u_texsize, gl_tex_dims[poly->texid][0], gl_tex_dims[poly->texid][1]);
          glUniform1f(gl_u_up, gl_tex_up[poly->texid] ? gl_tex_up[poly->texid] : 1.0f);
        }
      }
      texid = poly->texid;
    }
    exact = GLTriVerts(poly, gl_ext_on ? &gl_ext[i] : 0, xs, ys, ws);
    box[0] = min(min(poly->uvs[0].x, poly->uvs[1].x), poly->uvs[2].x);
    box[1] = min(min(poly->uvs[0].y, poly->uvs[1].y), poly->uvs[2].y);
    box[2] = max3(poly->uvs[0].x, poly->uvs[1].x, poly->uvs[2].x);
    box[3] = max3(poly->uvs[0].y, poly->uvs[1].y, poly->uvs[2].y);
    for (ii=0;ii<vert_count;ii++) {
      gl_vertex *vert;
      idx = poly->type == 3 ? line_idxs[ii] : ii;
      /* colors are full-range 32 bit values (as passed to glColor3ui) */
      GLBatchVertex(exact ? xs[idx] : poly->verts[idx].x, exact ? ys[idx] : poly->verts[idx].y,
        poly->colors[idx].r / 4294967295.0f,
        poly->colors[idx].g / 4294967295.0f,
        poly->colors[idx].b / 4294967295.0f,
        1.0f,
        poly->uvs[idx].x, poly->uvs[idx].y);
      vert = &gl_batch[gl_batch_count-1];
      if (exact) { vert->w = ws[idx]; }
      vert->box[0] = box[0]; vert->box[1] = box[1]; vert->box[2] = box[2]; vert->box[3] = box[3];
      vert->kind = (float)(((poly->flags & 0x10) ? 1 : 0) | ((poly->flags & 0x20) ? 2 : 0));
    }
  }
  GLBatchFlush(mode);
  glDisable(GL_BLEND);
  glUniform1f(gl_u_blendadd, 0.0f);
  glUniform1f(gl_u_solid, 0.0f);
  glUniform1f(gl_u_soft, 0.0f);
  glUniform4f(gl_u_fog, 0, 0, 0, 0);
  glUniform1f(gl_u_water, 0.0f);
  glUniform1f(gl_u_filter, 0.0f);
  glUniform1f(gl_u_texscale, 0.0f);
  glBindTexture(GL_TEXTURE_2D, 0);
  glBlendEquation(GL_FUNC_ADD);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}
#else
void GLDrawPrims(void *data, int count) {
  poly3i *poly;
  int i, ii, texid, flags;

  texid = -1;
  flags = 3;
  poly = (poly3i*)data;
  glActiveTexture(GL_TEXTURE0);
  glDisable(GL_TEXTURE_2D);
  glEnable(GL_BLEND);
  for (i=0;i<count;i++,poly++) {
    if (poly->type == 3)
      glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    else
      glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    if (poly->flags != flags) {
      if (poly->flags == 2) { glBlendEquation(GL_FUNC_REVERSE_SUBTRACT); }
      else if (flags == 2)  { glBlendEquation(GL_FUNC_ADD); }
      switch (poly->flags) {
      case 0:
      case 3:
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        break;
      case 1:
        glBlendFunc(GL_ONE, GL_ONE);
        break;
      case 2:
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_COLOR);
        break;
      }
      flags = poly->flags;
    }
    if (poly->texid != texid) {
      if (poly->texid == -1) { glDisable(GL_TEXTURE_2D); }
      else {
        if (texid == -1) { glEnable(GL_TEXTURE_2D); }
        glBindTexture(GL_TEXTURE_2D, poly->texid);
        glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
        glTexEnvf(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE);
        glTexEnvf(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_MODULATE);
        glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE, 2.0f);
      }
      texid = poly->texid;
    }
    glBegin(GL_TRIANGLES);
    for (ii=0;ii<3;ii++) {
      glColor3ui(poly->colors[ii].r, poly->colors[ii].g, poly->colors[ii].b);
      glTexCoord2f(poly->uvs[ii].x, poly->uvs[ii].y);
      glVertex3i(poly->verts[ii].x, poly->verts[ii].y, -1);
    }
    glEnd();
  }
  glDisable(GL_BLEND);
  glDisable(GL_TEXTURE_2D);
  glBindTexture(GL_TEXTURE_2D, 0);
  glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
  glBlendEquation(GL_FUNC_ADD);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}
#endif /* C1_GLES2 */

void **GLGetPrimsTail() {
  return &context.prims_tail;
}

void GLResetOT(void *ot, int len) {
  prim_struct *link;
  int i;

  link = (prim_struct*)ot;
  for (i=0;i<len;i++,link++) {
    link->type = 0;
    link->next = link+1;
  }
}

void GLAddPrim(void *prim, int idx) {
  prim_struct *ps, *it, *next;

  ps = (prim_struct*)prim;
  if (!context.ot[idx]) { return; }
  for (it=context.ot[idx];(next=PRIM_NEXT(it))&&next->type;it=next) { /* empty */ }
  PRIM_SETNEXT(it,ps);
  PRIM_SETNEXT(ps,next);
}

/*
 * until another solution is found, for now it is necessary to convert all primitives
 * which are processed by glDrawArrays to triangles, in their order in the OT.
 *
 * alternatives are to
 * 1) a) iterate the OT and group contiguous primitives of the same type;
 *    b) perform a glDrawArrays call for each group
 * 2) manually generate tris instead of quads in sw gfx code
 */
void *trimem=0;
static void GLConvertToTris(void *ot, poly3i **tris, int *count) {
  prim_struct *prim;
  poly3i tri;
  size_t size;
  uint8_t *src, *dst;
  int i, j, k;
  int ot_idx, idx;

  if (count)
    *count = 0;
  context.prims_tail = context.prims_head;
  /* iterate ot and compute total size of converted tris */
  src = (uint8_t*)ot;
  prim = (prim_struct*)src;
  size = 0;
  while (prim) {
    if (prim->type == 1) { size += sizeof(poly3i); }
    else if (prim->type >= 2) { size += sizeof(poly3i)*2; }
    prim = (prim_struct*)PRIM_NEXT(prim);
  }
  if (trimem==0)
    trimem=calloc(1,0x800000);
  *tris=trimem;
  prim = (prim_struct*)src;
  src = (uint8_t*)prim;
  dst = (uint8_t*)*tris;
  ot_idx = 0;
  while ((src = (uint8_t*)prim)) {
    if (prim->type == 1) {
      *(poly3i*)dst = *(poly3i*)src;
      dst += sizeof(poly3i);
      ++(*count);
    }
    else if (prim->type >= 2) {
      int idxs[4] = {0,1,3,2};
      for (j=0;j<2;j++) {
        for (k=0;k<3;k++) {
          idx = idxs[((j*2)+k)%4];
          tri.type = prim->type == 2 ? 1: 3;
          tri.next = 0;
          tri.verts[k] = ((poly4i*)src)->verts[idx];
          tri.colors[k] = ((poly4i*)src)->colors[idx];
          tri.texid = ((poly4i*)src)->texid;
          if (prim->type == 3) {
            tri.texid = -1;
            tri.type = 3;
          }
          tri.flags = ((poly4i*)src)->flags;
          tri.uvs[k] = ((poly4i*)src)->uvs[idx];
        }
        *(poly3i*)dst = tri;
        dst += sizeof(poly3i);
        ++(*count);
      }
    }
    else if (prim->type == 0) { ot_idx++; }
    prim = (prim_struct*)PRIM_NEXT(prim);
  }
#ifdef C1_GLES2
  /* exact vertices: looked up by the rounded ones, before they are flipped */
  if (*count > gl_ext_cap) {
    free(gl_ext);
    gl_ext_cap = *count + 4096;
    gl_ext = malloc(gl_ext_cap * sizeof(gl_tri_ext));
  }
  dst = (uint8_t*)*tris;
  for (i=0;i<*count && gl_ext;i++) {
    gl_ext[i].found = 0;
    if (enh_flags & (ENH_PERSP|ENH_SUBPIXEL|ENH_INTERP)) {
      for (j=0;j<3;j++) {
        vec *v = &((poly3i*)dst)->verts[j];
        if (EnhLookup(v->x, v->y, v->z, &gl_ext[i].v[j])) { gl_ext[i].found |= 1 << j; }
      }
    }
    dst += sizeof(poly3i);
  }
#endif
  dst = (uint8_t*)*tris;
  for (i=0;i<*count;i++) {
    for (j=0;j<3;j++) {
#ifdef CFLAGS_GFX_SW_PERSP
      ((poly3i*)dst)->verts[j].z = -1;
#endif
      ((poly3i*)dst)->verts[j].y = -((poly3i*)dst)->verts[j].y;
      ((poly3i*)dst)->colors[j].a = ~0; /* for now */
    }
    dst += sizeof(poly3i);
  }
}

static poly3i *gl_tris = 0;
static int gl_tris_count = -1; /* converted already for this frame */

static void GLDraw(void *ot) {
  poly3i *tris;
  int count;

  if (gl_tris_count >= 0) { tris = gl_tris; count = gl_tris_count; }
  else { GLConvertToTris(ot, &tris, &count); }
  gl_tris_count = -1;
#ifdef C1_GLES2
  gl_ext_alpha = 1.0f;
  gl_ext_on = gl_ext != 0;
#endif
#ifdef __EMSCRIPTEN__
  web_debug[1] = count;
#endif
  GLDrawPrims(tris, count);
#ifdef C1_GLES2
  gl_ext_on = 0;
#endif
}

int GLRoundTicks(int ticks) {
  if (ticks < 0)
    return 34;
  if (ticks < 19)
    return 17; /* 1/2 frame */
  if (ticks < 36)
    return 34; /* 1 frame */
  if (ticks < 53)
    return 51; /* 1 1/2 frames */
  return ticks;
}

static void GLDrawBg();
void GLClear() {

#ifdef C1_GLES2
  GLBindTarget();
  GLUpdateScreen();
  glClear(GL_COLOR_BUFFER_BIT);
  /* equivalent of the glFrustum call below for vertices at z=-1 */
  gl_scale[0] = 2.0f/screen.w;
  gl_scale[1] = 2.0f/screen.h;
  gl_offset[0] = screen.x+(screen.w/2.0f);
  gl_offset[1] = screen.y+(screen.h/2.0f);
  GLSetProjection(gl_scale[0], gl_scale[1], gl_offset[0], gl_offset[1]);
#else
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glLoadIdentity();
  // glViewport(0, 0, screen.w, screen.h);
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glFrustum(screen.x, screen.x+screen.w, screen.y, screen.y+screen.h,
            1.0, 100000.0);
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
#endif
  GLDrawBg();
}

/* the background colors of the frame */
static void GLDrawBg() {
  zone_header *header;
  rgb8 fill;
  int fh;

  if (!(cur_display_flags & 0x80000)) {
    /* fill bg color(s) */
    header = (zone_header*)cur_zone->items[0];
    fh = header->vram_fill_height;
    if (cur_display_flags & 0x2000) {
      fill = vram_fill_color;
      GLDrawRect(0,  12+0, 512,     fh, fill.r, fill.g, fill.b); /* top color */
      fill = header->vram_fill;
      GLDrawRect(0, 12+fh, 512, 216-fh, fill.r, fill.g, fill.b); /* bottom color */
    }
    else {
      GLDrawRect(0,  12+0, 512, 216, 0, 0, 0);
    }
  }
}

#ifdef C1_GLES2
/* Draws and shows a frame between the one on screen and the coming one
   (its primitives are ready while the engine waits for the display),
   alpha of the way. The vertices move from where they were in the last
   frame to where they are now (enh.c); everything else is the coming frame. */
static void GLDrawMid(float alpha) {
  int f;

  if (!gl_mid_fbo || gl_mid_w != gl_fbo_w || gl_mid_h != gl_fbo_h) {
    GLMakeTarget(&gl_mid_fbo, &gl_mid_tex, gl_fbo_w, gl_fbo_h, GL_LINEAR);
    gl_mid_w = gl_fbo_w; gl_mid_h = gl_fbo_h;
  }
  if (gl_tris_count < 0) { GLConvertToTris(context.ot, &gl_tris, &gl_tris_count); }
  glBindFramebuffer(GL_FRAMEBUFFER, gl_mid_fbo);
  glViewport(0, 0, gl_fbo_w, gl_fbo_h);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  GLSetProjection(gl_scale[0], gl_scale[1], gl_offset[0], gl_offset[1]);
  GLDrawBg();
  gl_ext_alpha = alpha;
  gl_ext_on = gl_ext != 0;
  GLDrawPrims(gl_tris, gl_tris_count);
  gl_ext_on = 0;
  gl_ext_alpha = 1.0f;
  WebDrawCredit();
  f = fade_counter; /* as GLUpdate does, without stepping the fade */
  if (f < -2) { GLDrawOverlay(f + 256); }
  else if (f < 0) { GLDrawOverlay(256); }
  else if (f > 0) { GLDrawOverlay(f); }
  GLDrawRect(0, 0, 512, 12, 0, 0, 0);
  GLDrawRect(0, 228, 512, 12, 0, 0, 0);
  GLPresentTex(gl_mid_tex);
  web_debug[19]++; /* interpolated frames shown */
  glBindFramebuffer(GL_FRAMEBUFFER, gl_fbo);
  glViewport(0, 0, gl_fbo_w, gl_fbo_h);
}
#endif

void GLUpdate() {
  int ticks_elapsed, elapsed_since;
  gl_input gl_input;

  if (callbacks.pre_update)
    (*callbacks.pre_update)();
  if (callbacks.input) {
    (*callbacks.input)(&gl_input);
  }
#ifdef CFLAGS_GUI
  ImGui_ImplOpenGL2_NewFrame();
#endif
  cur_display_flags = next_display_flags;  /* copy display/animate flags */
  vram_fill_color = next_vram_fill_color;
  if (!paused && (cur_display_flags & 0x1000))
    draw_count++;
  AudioUpdate();
  ticks_elapsed = GetTicksElapsed();
  context.sync_stamp = ticks_elapsed;
  if (pbak_state == 0)
    ticks_cur_frame = ticks_elapsed - context.draw_stamp; /* time elapsed between current sync and previous draw  */
  else
    ticks_cur_frame = 17; /* default to 17 */
#ifdef __EMSCRIPTEN__
  /* time spent working (game logic + drawing) since the last wait ended */
  if (web_resume_time != 0)
    web_debug[2] = (int32_t)((emscripten_get_now() - web_resume_time) * 1000.0);
  web_debug[0]++;
#endif
#ifdef __EMSCRIPTEN__
  /* The wait advances one display refresh at a time, and refresh times
     jitter by a millisecond or so. Waiting for the full 34 ticks (32.8 ms)
     would miss the second refresh of a 60 Hz display (33.3 ms) whenever it
     came slightly early, and take a third one: 20 fps for that frame. 32
     ticks leave room for the jitter and select the same refresh. */
  while (ticks_elapsed - context.draw_stamp < 32) {
    { /* a busy wait would freeze the browser tab */
      uint32_t skip_size;
      uint8_t *skip = TexturesCacheRegion(&skip_size);
      double loaded = WebWaitFrame((uint32_t)(uintptr_t)sbrk(0), (uint32_t)(uintptr_t)skip, skip_size);
      if (loaded != 0) { /* a save state was loaded: carry its clock over */
        extern int32_t ticks_base;
        ticks_base += (int32_t)(loaded * (1000000.0 / 963765.0));
        extern void WebAudioReopen();
        TexturesReset(); /* left out of the state: rebuilt from the pages */
        WebRedrawImage(); /* a loading picture lives only on the GPU */
        WebAudioReopen(); /* so does the page's audio node */
        { extern void WebMidiRestart(); WebMidiRestart(); } /* music starts over */
        gl_tris_count = -1;
      }
      ticks_elapsed = GetTicksElapsed();
      /* a refresh before the coming frame is due: show it a frame between */
      if (loaded == 0 && (enh_flags & ENH_INTERP) && ticks_elapsed - context.draw_stamp < 32
       && ns.draw_skip_counter == 0 && !web_image_frame && gl_fbo && !document_hidden()) {
        float a = (ticks_elapsed - context.draw_stamp) / 34.0f;
        if (a > 0.05f && a < 0.95f) { GLDrawMid(a); }
      }
    }
    ticks_elapsed = GetTicksElapsed();
  }
#else
  while (ticks_elapsed - context.draw_stamp < 34) {
    ticks_elapsed = GetTicksElapsed();
  }
#endif
#ifdef __EMSCRIPTEN__
  web_resume_time = emscripten_get_now();
#endif
  if (pbak_state == 2)
    SetTicksElapsed(cur_pbak_frame->ticks_elapsed);
  ticks_elapsed = GetTicksElapsed();
  elapsed_since = ticks_elapsed - context.draw_stamp; /* time elapsed between draws */
  context.draw_stamp = ticks_elapsed;
  context.ticks_per_frame = GLRoundTicks(elapsed_since); /* record rounded tick count */
#ifdef C1_GLES2
  if (gl_hd_pending >= 0) { /* remade from the texture pages, as after a load */
    gl_hd_textures = gl_hd_pending;
    gl_hd_pending = -1;
    TexturesReset();
    gl_tris_count = -1;
  }
#endif
  TexturesUpdate();
  if (ns.draw_skip_counter > 0)
    ns.draw_skip_counter--;
  if (ns.draw_skip_counter == 0)
    GLDraw(context.ot);
#ifdef C1_GLES2
  WebDrawCredit();
#endif
  GLResetPrims(&context);
  if (fade_counter != 0) { /* brightness */
    if (fade_counter < -2) {
      fade_counter += fade_step;
      GLDrawOverlay(fade_counter + 256);
      if (fade_counter == 0 && !(cur_display_flags & 0x200000))
        fade_counter = -2;
    }
    else if (fade_counter < 0) {
      GLDrawOverlay(256);
      fade_counter = -1;
    }
    else {
      fade_counter -= fade_step;
      GLDrawOverlay(fade_counter);
    }
  }
  /* simulate draw area clipping behavior in orig impl */
  GLDrawRect(0, 0, 512, 12, 0, 0, 0);
  GLDrawRect(0, 228, 512, 12, 0, 0, 0);
#ifdef CFLAGS_GUI
  GuiUpdate();
  GuiDraw();
  ImGui_ImplOpenGL2_RenderDrawData(igGetDrawData());
#endif
#ifdef C1_GLES2
  GLPresent();
#endif
  if (callbacks.post_update)
    (*callbacks.post_update)();
#ifdef C1_GLES2
  /* anything drawn from here on belongs to the next frame */
  glBindFramebuffer(GL_FRAMEBUFFER, gl_fbo);
  glViewport(0, 0, gl_fbo_w, gl_fbo_h);
  web_image_frame = 0;
  EnhEndFrame();
#endif
}

#ifdef __EMSCRIPTEN__
extern lid_t cur_lid;
extern gool_object *crash;
extern int WebTitleState();

/* Snapshot of engine state for the page's debug panel: 16 int32 values.
   [0] frames presented  [1] triangles in the last frame
   [2] work time of the last frame, in microseconds
   [3] level id  [4] draw count  [5] paused  [6] ticks per frame
   [7] lives  [8] wumpa fruit  [9] boxes
   [10] 1 if the player object exists, then [11..13] its position
   [14] [15] size of the offscreen render target
   [16] state of the title sequence (5 = main menu), or -1 outside it
   [17] most objects with a bound in one frame, [18] most zone query results
        (both since the page started; see object_bounds and ZoneQueryOctrees) */
EMSCRIPTEN_KEEPALIVE int32_t *WebDebugInfo() {
  web_debug[3] = (int32_t)cur_lid;
  web_debug[4] = draw_count;
  web_debug[5] = paused;
  web_debug[6] = context.ticks_per_frame;
  web_debug[7] = life_count >> 8;
  web_debug[8] = fruit_count >> 8;
  web_debug[9] = box_count >> 8;
  web_debug[16] = WebTitleState();
  { extern float enh_last_max_w; zone_header *zh = cur_zone ? (zone_header*)cur_zone->items[0] : 0;
    web_debug[20] = zh ? zh->visibility_depth : 0; web_debug[21] = (int32_t)enh_last_max_w;
    web_debug[22] = zh ? zh->water_y : 0; web_debug[23] = zh ? zh->flags : 0; }
  web_debug[17] = web_max_bounds;
  web_debug[18] = web_max_results;
  web_debug[10] = crash != 0;
  if (crash) {
    web_debug[11] = crash->trans.x;
    web_debug[12] = crash->trans.y;
    web_debug[13] = crash->trans.z;
  }
  return web_debug;
}
#endif
