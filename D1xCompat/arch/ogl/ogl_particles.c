/*
 * ogl_particles: Enhanced Explosions. See include/ogl_particles.h.
 *
 * Sparks and embers are streaks from where they are to where they were a moment ago, drawn
 * additively (they glow, and bloom in HDR). Smoke puffs are soft round billboards, alpha
 * blended back to front. Both are drawn after the world with the depth test on and depth
 * writes off, so walls and robots hide them. The vertices are made in view space, as the game
 * sends its own (x, y, -z), and go through the game's projection.
 */

#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "config.h"
#include "ogl_init.h"
#include "ogl_fx.h"
#include "ogl_particles.h"
#include "console.h"
#include "game.h"
#include "args.h"
#include "multi.h"
#include "../../3d/globvars.h"
#include "newdemo.h"
#include "segment.h"
#include "gameseg.h"
#include "wall.h"

#define PT_MAX      4096
#define PT_HEAT_MAX 8

enum { PT_SPARK, PT_EMBER, PT_SMOKE };

typedef struct
{
	float p[3], v[3];
	float age, life;
	float size, grow;      /* width (sparks) or radius (smoke); growth per second */
	float drag;
	float shade;           /* smoke: how dark; sparks: how hot */
	float alpha;           /* smoke: how thick at its thickest */
	unsigned char kind;
	unsigned char drop;    /* a droplet of the fusion splat, floating off the wall */
	unsigned char lava;    /* smoke off lava: lit warm from below all its life */
	unsigned char thru;    /* the observer outline: drawn in a second pass without depth, so it shows through walls */
	unsigned char tinted;  /* a missile's trail: glows in tint, fading to grey */
	unsigned char placed;  /* seg has been looked up */
	int seg;               /* the cube it is in, -1 unknown */
	float tint[3];
} pt_particle;

typedef struct { float p[3], radius, age, life; } pt_heat;

static pt_particle pt[PT_MAX];
static int pt_n;
static int pt_seg_hint, pt_seg_cached = -1; /* see pt_find_seg */
static pt_heat pt_heats[PT_HEAT_MAX];
static int pt_nheat;
#define PT_RING_MAX 12
static pt_heat pt_rings[PT_RING_MAX]; /* shockwave rings: a place, the widest radius, an age */
static int pt_nring;
#define PT_AURA_MAX 24
static struct { float p[3], f[3], size; double when; int objnum; } pt_auras[PT_AURA_MAX];
static int pt_naura;
#define PT_HIT_MAX 24
static struct { float p[3], size, life, age, seed; } pt_goos[PT_HIT_MAX]; /* fusion wall hits */
static int pt_ngoo;
static float pt_ring_col[PT_RING_MAX][3];
static int pt_nlava;              /* lava faces seen lately (lava smoke, below) */
static double pt_last = -1;
static unsigned pt_seed = 0x2545F491u;

static GLuint pt_prog, pt_vao, pt_vbo;
static int pt_broken;
static float *pt_verts;
static int pt_verts_cap;

extern int ogl_fx_enhanced_allowed(void);

int ogl_particles_enabled(void)
{
	return ogl_fx_enhanced_allowed(); // 1.1 compat: sparks and embers follow the lighting switch; all smoke is off below
}

static float pt_rand(void)
{
	pt_seed ^= pt_seed << 13;
	pt_seed ^= pt_seed >> 17;
	pt_seed ^= pt_seed << 5;
	return (pt_seed & 0xFFFFFF) / 16777216.0f;
}

static float pt_range(float a, float b)
{
	return a + (b - a) * pt_rand();
}

/* a random direction */
static void pt_dir(float d[3])
{
	float z = pt_range(-1, 1), a = pt_range(0, 6.2831853f), r = sqrtf(1 - z * z);
	d[0] = r * cosf(a);
	d[1] = r * sinf(a);
	d[2] = z;
}

static int pt_spawn_thru, pt_thru_pass; /* spawning / drawing the through-the-walls sparks */

static pt_particle *pt_new(void)
{
	if (pt_n >= PT_MAX)
		return NULL;
	memset(&pt[pt_n], 0, sizeof(pt[0]));
	pt[pt_n].thru = (unsigned char)pt_spawn_thru;
	return &pt[pt_n++];
}

void ogl_particles_clear(void)
{
	pt_n = pt_nheat = pt_nring = pt_ngoo = pt_naura = 0;
	pt_nlava = 0;
	pt_seg_cached = -1;
}

int ogl_particles_quiet;

void ogl_particles_ring(const float pos[3], float radius, float life, const float color[3])
{
	pt_heat *r;
	if (!ogl_particles_enabled() || radius <= 0 || pt_nring >= PT_RING_MAX)
		return;
	memcpy(pt_ring_col[pt_nring], color, sizeof(pt_ring_col[0]));
	r = &pt_rings[pt_nring++];
	memcpy(r->p, pos, sizeof(r->p));
	r->radius = radius;
	r->age = 0;
	r->life = life;
}

void ogl_particles_fusion_hit(const float pos[3], float size, float life)
{
	if (!ogl_particles_enabled() || size <= 0 || life <= 0 || pt_ngoo >= PT_HIT_MAX)
		return;
	memcpy(pt_goos[pt_ngoo].p, pos, sizeof(pt_goos[0].p));
	pt_goos[pt_ngoo].size = size;
	pt_goos[pt_ngoo].life = life;
	pt_goos[pt_ngoo].age = 0;
	pt_goos[pt_ngoo].seed = pt_range(0, 1);
	pt_ngoo++;
}

/* engine glows: made while the ships are drawn, shown and forgotten by the next ogl_particles_draw */
#define PT_ENGINE_MAX 128
static struct { float p[3], back[3], right[3], up[3], off[3], size, level; int disc; } pt_eng[PT_ENGINE_MAX];
static int pt_neng;

/* back: unit vector pointing out of the engine (the way the exhaust goes), so the glow can trail along it */
void ogl_particles_engine(const float pos[3], const float back[3], float size, float level)
{
	/* engine glows are always on, whatever the Enhanced Explosions (particles) option or a host's setting says */
	if (!ogl_fx_enhanced_allowed() || level <= 0.0f || size <= 0.0f || pt_neng >= PT_ENGINE_MAX)
		return;
	memcpy(pt_eng[pt_neng].p, pos, sizeof(pt_eng[0].p));
	memcpy(pt_eng[pt_neng].back, back, sizeof(pt_eng[0].back));
	pt_eng[pt_neng].size = size;
	pt_eng[pt_neng].level = level > 1.0f ? 1.0f : level;
	pt_eng[pt_neng].disc = 0;
	pt_neng++;
}

/* the second glow of an engine: a flat disc fixed to the ship (right and up span it, so it faces straight back along the
 * exhaust), not turned toward the camera. Round from behind, a thin edge from the side. */
void ogl_particles_engine_disc(const float pos[3], const float right[3], const float up[3], const float off[3], float radius, float level)
{
	if (!ogl_fx_enhanced_allowed() || level <= 0.0f || radius <= 0.0f || pt_neng >= PT_ENGINE_MAX)
		return;
	memcpy(pt_eng[pt_neng].p, pos, sizeof(pt_eng[0].p));
	memcpy(pt_eng[pt_neng].right, right, sizeof(pt_eng[0].right));
	memcpy(pt_eng[pt_neng].up, up, sizeof(pt_eng[0].up));
	memcpy(pt_eng[pt_neng].off, off, sizeof(pt_eng[0].off));
	pt_eng[pt_neng].size = radius;
	pt_eng[pt_neng].level = level > 1.0f ? 1.0f : level;
	pt_eng[pt_neng].disc = 1;
	pt_neng++;
}

void ogl_particles_explosion(const float pos[3], float size, int flags, const float tint[3])
{
	int i, n_sparks, n_embers, n_smoke;
	float k;
	if (!ogl_particles_enabled() || size <= 0)
		return;
	if (ogl_particles_quiet)
		flags |= OGL_PT_QUIET;
	if (flags & OGL_PT_QUIET)
	{
		/* a light or monitor shot out: a few sparks */
		n_sparks = 6;
		n_embers = 0;
		n_smoke = 0;
		k = 0.7f;
		size = 2.0f;
	}
	else if (size < 4.0f || (flags & OGL_PT_IMPACT))
	{
		/* a shot hitting something: a quick spray of sparks */
		if (size > 3.5f)
			size = 3.5f;
		n_sparks = 4 + (int)(size * 2);
		n_embers = 0;
		n_smoke = 0;   /* no smoke puff on a hit: it showed as a dark blotch behind the flash */
		k = 0.6f + size * 0.15f;
	}
	else
	{
		n_sparks = 14 + (int)(size * 1.5f);
		n_embers = 4 + (int)(size * 0.5f);
		n_smoke = 4 + (int)(size * 0.4f);
		k = size / 8.0f;
		if (k > 1.5f) k = 1.5f;
		if (n_sparks > 40) n_sparks = 40;
		if (n_embers > 12) n_embers = 12;
		if (n_smoke > 10) n_smoke = 10;
		if (0 && pt_nheat < PT_HEAT_MAX) // 1.1 compat: no heat shimmer
		{
			pt_heat *h = &pt_heats[pt_nheat++];
			memcpy(h->p, pos, sizeof(h->p));
			h->radius = size * 1.8f;
			h->age = 0;
			h->life = 0.7f + size * 0.02f;
		}
	}
	for (i = 0; i < n_sparks; i++)
	{
		pt_particle *s = pt_new();
		int impact = n_embers == 0;
		float d[3], sp = impact ? pt_range(8, 22) : pt_range(20, 55) * k;
		if (!s) break;
		pt_dir(d);
		memcpy(s->p, pos, sizeof(s->p));
		s->v[0] = d[0] * sp; s->v[1] = d[1] * sp; s->v[2] = d[2] * sp;
		s->age = 0;
		s->life = impact ? pt_range(0.15f, 0.35f) : pt_range(0.25f, 0.55f) * (0.8f + 0.2f * k);
		s->size = pt_range(0.06f, 0.12f) * (0.7f + 0.3f * k);
		s->grow = 0;
		s->drag = impact ? 6.0f : 4.0f;
		s->shade = pt_range(0.8f, 1.0f);
		s->kind = PT_SPARK;
		if (tint) { s->tinted = 1; s->tint[0] = tint[0]; s->tint[1] = tint[1]; s->tint[2] = tint[2]; }
	}
	for (i = 0; i < n_embers; i++)
	{
		pt_particle *s = pt_new();
		float d[3], sp = pt_range(6, 20) * k;
		if (!s) break;
		pt_dir(d);
		memcpy(s->p, pos, sizeof(s->p));
		s->v[0] = d[0] * sp; s->v[1] = d[1] * sp; s->v[2] = d[2] * sp;
		s->age = 0;
		s->life = pt_range(0.8f, 1.6f);
		s->size = pt_range(0.14f, 0.28f) * (0.7f + 0.3f * k);
		s->grow = 0;
		s->drag = 1.8f;
		s->shade = pt_range(0.6f, 1.0f);
		s->kind = PT_EMBER;
		if (tint) { s->tinted = 1; s->tint[0] = tint[0]; s->tint[1] = tint[1]; s->tint[2] = tint[2]; }
	}
	if (GameArg.GfxNoBlastSmoke)
		n_smoke = 0; /* -noblastsmoke (always on in the 1.1 compat build): the blast's own smoke only; trails and lava haze are made elsewhere */
	for (i = 0; i < n_smoke; i++)
	{
		pt_particle *s = pt_new();
		float d[3], sp = pt_range(0.8f, 2.5f) * (size < 4.0f ? 0.5f : k), off = size * 0.2f * pt_rand();
		if (!s) break;
		pt_dir(d);
		s->p[0] = pos[0] + d[0] * off; s->p[1] = pos[1] + d[1] * off; s->p[2] = pos[2] + d[2] * off;
		s->v[0] = d[0] * sp; s->v[1] = d[1] * sp; s->v[2] = d[2] * sp;
		s->age = 0;
		s->life = size < 4.0f ? pt_range(0.6f, 1.0f) : pt_range(1.8f, 3.0f);
		s->size = size < 4.0f ? size * 0.35f : size * pt_range(0.22f, 0.36f);
		s->grow = size < 4.0f ? size * 0.3f : size * pt_range(0.1f, 0.18f);
		s->drag = 0.9f;
		s->shade = pt_range(0.28f, 0.40f);       /* lighter: dark smoke showed as black blotches behind a blast */
		s->alpha = size < 4.0f ? 0.20f : 0.30f;
		s->kind = PT_SMOKE;
		if (tint) { s->tinted = 2; s->tint[0] = tint[0]; s->tint[1] = tint[1]; s->tint[2] = tint[2]; }  /* the blast's light on it takes the weapon's colour, not orange */
	}
}

/* the last few exhaust points, so each engine's trail is filled in from its last blob */
#define PT_TRAIL_SLOTS 8
static float pt_trail_last[PT_TRAIL_SLOTS][3];
static double pt_trail_when[PT_TRAIL_SLOTS] = { -1, -1, -1, -1, -1, -1, -1, -1 };
static double pt_now;

static void pt_trail_puff(const float pos[3], float size, float young)
{
	pt_particle *s = pt_new();
	float d[3], sp = pt_range(0.4f, 1.2f), off = size * 0.15f * pt_rand();
	if (!s)
		return;
	pt_dir(d);
	s->p[0] = pos[0] + d[0] * off; s->p[1] = pos[1] + d[1] * off; s->p[2] = pos[2] + d[2] * off;
	s->v[0] = d[0] * sp; s->v[1] = d[1] * sp; s->v[2] = d[2] * sp;
	s->life = pt_range(0.9f, 1.5f);
	s->age = young * 0.2f;                 /* the ones filled in behind are a moment older */
	s->size = size * pt_range(0.45f, 0.6f);
	s->grow = size * pt_range(0.4f, 0.6f);
	s->drag = 1.5f;
	s->shade = pt_range(0.3f, 0.42f);   /* paler than a blast's smoke: hot exhaust */
	s->alpha = 0.22f;
	s->kind = PT_SMOKE;
}

void ogl_particles_trail(const float pos[3], float size)
{
	int i, best = -1, oldest = 0, n;
	float bd = 12.0f;
	if (1 || !ogl_particles_enabled()) // 1.1 compat: no smoke trails
		return;
	/* this engine's last point: the nearest recent one */
	for (i = 0; i < PT_TRAIL_SLOTS; i++)
	{
		float dx = pos[0] - pt_trail_last[i][0], dy = pos[1] - pt_trail_last[i][1], dz = pos[2] - pt_trail_last[i][2];
		float d = sqrtf(dx * dx + dy * dy + dz * dz);
		if (pt_trail_when[i] >= 0 && pt_now - pt_trail_when[i] < 0.3 && pt_now >= pt_trail_when[i] && d < bd)
		{
			bd = d;
			best = i;
		}
		if (pt_trail_when[i] < pt_trail_when[oldest])
			oldest = i;
	}
	if (best >= 0)
	{
		/* puffs along the way from there, about one per 0.6 units */
		const float *q = pt_trail_last[best];
		n = (int)(bd / 0.6f);
		if (n > 12)
			n = 12;
		for (i = 1; i <= n; i++)
		{
			float t = (float)i / (n + 1), m[3];
			m[0] = q[0] + (pos[0] - q[0]) * t; m[1] = q[1] + (pos[1] - q[1]) * t; m[2] = q[2] + (pos[2] - q[2]) * t;
			pt_trail_puff(m, size, 1.0f - t);
		}
	}
	else
		best = oldest;
	pt_trail_puff(pos, size, 0.0f);
	memcpy(pt_trail_last[best], pos, sizeof(pt_trail_last[best]));
	pt_trail_when[best] = pt_now;
}

/* missile smoke: a thin trail from each missile in flight */
#define PT_MISSILE_OBJS 1000
static float pt_mis_last[PT_MISSILE_OBJS][3];
static double pt_mis_when[PT_MISSILE_OBJS];
static int pt_mis_sig[PT_MISSILE_OBJS];
static float pt_mis_tint[PT_MISSILE_OBJS][3];
static unsigned char pt_mis_tinted[PT_MISSILE_OBJS];

static void pt_missile_puff(const float pos[3], float size, float young, const float *tint)
{
	pt_particle *s = pt_new();
	float d[3], sp = pt_range(0.2f, 0.8f);
	if (!s)
		return;
	pt_dir(d);
	memcpy(s->p, pos, sizeof(s->p));
	s->v[0] = d[0] * sp; s->v[1] = d[1] * sp; s->v[2] = d[2] * sp;
	s->life = pt_range(0.27f, 0.43f);     /* a short trail */
	s->age = young * 0.05f;               /* the ones filled in behind are a moment older */
	s->size = size * pt_range(0.3f, 0.4f);   /* thin, not plumy */
	s->grow = size * pt_range(0.45f, 0.7f);
	s->drag = 2.0f;
	s->shade = pt_range(0.38f, 0.5f);     /* pale exhaust */
	s->alpha = 0.24f;
	s->kind = PT_SMOKE;
	if (tint)
	{
		s->tinted = 1;
		s->tint[0] = tint[0]; s->tint[1] = tint[1]; s->tint[2] = tint[2];
		s->alpha = 0.34f;                /* a coloured trail reads thicker than grey */
	}
}

void ogl_particles_missile(int objnum, int signature, const float pos[3], float size, const float tint[3])
{
	int i, n;
	if (1 || !ogl_particles_enabled() || objnum < 0 || objnum >= PT_MISSILE_OBJS) // 1.1 compat: no missile smoke
		return;
	if (size < 1.0f)
		size = 1.0f;
	if (size > 3.0f)
		size = 3.0f;
	if (pt_mis_sig[objnum] == signature && pt_mis_when[objnum] > 0 && pt_now - pt_mis_when[objnum] < 0.3 && pt_now >= pt_mis_when[objnum])
	{
		/* puffs along the way since last frame, about one per 1.5 units */
		const float *q = pt_mis_last[objnum];
		float dx = pos[0] - q[0], dy = pos[1] - q[1], dz = pos[2] - q[2];
		float d = sqrtf(dx * dx + dy * dy + dz * dz);
		if (pt_now == pt_mis_when[objnum] || d < 1.5f)
			return;  /* not far enough yet: keep the old point */
		n = (int)(d / 1.5f);
		if (n > 16)
			n = 16;
		if (pt_n < PT_MAX - 600)
			for (i = 1; i <= n; i++)
			{
				float t = (float)i / n, m[3];
				m[0] = q[0] + dx * t; m[1] = q[1] + dy * t; m[2] = q[2] + dz * t;
				pt_missile_puff(m, size, 1.0f - t, pt_mis_tinted[objnum] ? pt_mis_tint[objnum] : NULL);
			}
	}
	memcpy(pt_mis_last[objnum], pos, sizeof(pt_mis_last[objnum]));
	pt_mis_tinted[objnum] = tint != NULL;
	if (tint)
		memcpy(pt_mis_tint[objnum], tint, sizeof(pt_mis_tint[objnum]));
	pt_mis_when[objnum] = pt_now;
	pt_mis_sig[objnum] = signature;
}

/* the fusion bolt's crackle: tiny jagged arcs of electricity snapping at its tail */
void ogl_particles_fusion(int objnum, int signature, const float pos[3])
{
	float go[3] = { 0, 0, 0 }, dir[3], d = 0;
	pt_particle *s;
	int c;
	if (!ogl_particles_enabled() || objnum < 0 || objnum >= PT_MISSILE_OBJS)
		return;
	if (pt_mis_sig[objnum] == signature && pt_mis_when[objnum] > 0 && pt_now >= pt_mis_when[objnum] && pt_now - pt_mis_when[objnum] < 0.3)
	{
		if (pt_now - pt_mis_when[objnum] < 0.032)
			return; /* not yet */
		for (c = 0; c < 3; c++)
		{
			go[c] = pos[c] - pt_mis_last[objnum][c];
			d += go[c] * go[c];
		}
		d = sqrtf(d);
		if (d > 0.01f)
			for (c = 0; c < 3; c++)
				go[c] /= d;
	}
	memcpy(pt_mis_last[objnum], pos, sizeof(pt_mis_last[objnum]));
	pt_mis_when[objnum] = pt_now;
	pt_mis_sig[objnum] = signature;
	for (c = 0; c < 2 && pt_n < PT_MAX - 600; c++)
	{
		int k;
		if (!(s = pt_new()))
			return;
		pt_dir(dir);
		for (k = 0; k < 3; k++)
		{
			s->p[k] = pos[k] + dir[k] * pt_range(0.1f, 0.7f);
			s->v[k] = go[k] * pt_range(50, 62);
		}
		s->life = pt_range(0.05f, 0.11f);
		s->size = pt_range(0.30f, 0.65f);
		s->shade = pt_range(0.0f, 6.28f); /* which way the arc lies */
		s->kind = PT_SMOKE;
		s->drop = 2;
	}
}

void ogl_particles_fusion_aura(int objnum, const float pos[3], const float fwd[3], float size)
{
	int i;
	if (!ogl_particles_enabled() || size <= 0)
		return;
	for (i = 0; i < pt_naura; i++)
		if (pt_auras[i].objnum == objnum)
			break;
	if (i == pt_naura)
	{
		if (pt_naura >= PT_AURA_MAX)
			return;
		pt_naura++;
	}
	memcpy(pt_auras[i].p, pos, sizeof(pt_auras[i].p));
	memcpy(pt_auras[i].f, fwd, sizeof(pt_auras[i].f));
	pt_auras[i].size = size;
	pt_auras[i].objnum = objnum;
	pt_auras[i].when = pt_now;
}

/* lava smoke: the lava faces seen lately */
#define PT_LAVA_MAX 96
typedef struct
{
	int id;
	float c[4][3];
	int nv;
	double seen;
	float budget;
} pt_lava;
static pt_lava pt_lavas[PT_LAVA_MAX];
static int pt_nlava, pt_lava_puffs;

void ogl_particles_lava_face(int id, int nv, const float *xyz)
{
	int i, slot = -1, oldest = 0;
	if (1 || !ogl_particles_enabled() || nv < 3) // 1.1 compat: no lava smoke
		return;
	for (i = 0; i < pt_nlava; i++)
	{
		if (pt_lavas[i].id == id)
		{
			slot = i;
			break;
		}
		if (pt_lavas[i].seen < pt_lavas[oldest].seen)
			oldest = i;
	}
	if (slot < 0)
	{
		slot = pt_nlava < PT_LAVA_MAX ? pt_nlava++ : oldest;
		pt_lavas[slot].id = id;
		pt_lavas[slot].budget = pt_rand();
	}
	if (nv > 4)
		nv = 4;
	if (pt_lavas[slot].seen != pt_now || pt_lavas[slot].nv < nv)
	{
		/* (a side drawn as two triangles comes in twice: keep the bigger) */
		memcpy(pt_lavas[slot].c, xyz, sizeof(float) * 3 * nv);
		pt_lavas[slot].nv = nv;
	}
	pt_lavas[slot].seen = pt_now;
}

static void pt_lava_puff(const float p[3])
{
	pt_particle *s = pt_new();
	if (!s)
		return;
	memcpy(s->p, p, sizeof(s->p));
	s->v[0] = pt_range(-0.4f, 0.4f);
	s->v[1] = pt_range(2.5f, 4.5f);   /* rising */
	s->v[2] = pt_range(-0.4f, 0.4f);
	s->age = 0;
	s->life = pt_range(3.0f, 4.5f);
	s->size = pt_range(2.2f, 3.4f);
	s->grow = pt_range(1.2f, 2.0f);
	s->drag = 0.15f;
	s->shade = pt_range(0.30f, 0.40f);  /* a pale haze, not soot */
	s->alpha = 0.28f;
	s->kind = PT_SMOKE;
	s->lava = 1;
	pt_lava_puffs++;
}

/* new lava smoke from the faces seen in the last moments, near the eye */
static void pt_lava_emit(float dt)
{
	const float eye[3] = { f2fl(View_position.x), f2fl(View_position.y), f2fl(View_position.z) };
	int i;
	for (i = 0; i < pt_nlava; i++)
	{
		pt_lava *l = &pt_lavas[i];
		float e1[3], e2[3], n[3], len, ctr[3] = { 0, 0, 0 }, d[3], dist, rate;
		int k, j;
		if (pt_now - l->seen > 0.25 || l->nv < 3)
			continue;
		for (k = 0; k < l->nv; k++)
			for (j = 0; j < 3; j++)
				ctr[j] += l->c[k][j] / l->nv;
		for (j = 0; j < 3; j++)
			d[j] = ctr[j] - eye[j];
		dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
		if (dist > 160.0f)
			continue;
		for (j = 0; j < 3; j++)
		{
			e1[j] = l->c[1][j] - l->c[0][j];
			e2[j] = l->c[l->nv - 1][j] - l->c[0][j];
		}
		n[0] = e1[1] * e2[2] - e1[2] * e2[1];
		n[1] = e1[2] * e2[0] - e1[0] * e2[2];
		n[2] = e1[0] * e2[1] - e1[1] * e2[0];
		len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
		if (len < 1e-4f)
			continue;
		/* the side we see it from */
		if (n[0] * (eye[0] - ctr[0]) + n[1] * (eye[1] - ctr[1]) + n[2] * (eye[2] - ctr[2]) < 0)
			len = -len;
		for (j = 0; j < 3; j++)
			n[j] /= len;
		if (n[1] < -0.5f)
			continue;  /* a lava ceiling: nothing rises from it */
		/* about a puff per second per 15x15 of lava floor; a fall by the width of its pool */
		rate = n[1] > 0.6f ? fabsf(len) / 230.0f : 1.4f;
		if (rate > 3.0f)
			rate = 3.0f;
		l->budget += rate * dt;
		while (l->budget >= 1.0f)
		{
			float p[3], u = pt_rand(), v = pt_rand();
			l->budget -= 1.0f;
			if (pt_lava_puffs >= 240 || pt_n > PT_MAX - 400)
				continue;
			if (n[1] > 0.6f)
			{
				/* a pool: anywhere over it, just above */
				for (j = 0; j < 3; j++)
					p[j] = l->c[0][j] + e1[j] * u + e2[j] * v * (1.0f - u) + n[j] * 0.8f;
			}
			else
			{
				/* a fall: along its lowest edge, out from it a little */
				int lo = 0, lo2;
				for (k = 1; k < l->nv; k++)
					if (l->c[k][1] < l->c[lo][1])
						lo = k;
				lo2 = l->c[(lo + 1) % l->nv][1] < l->c[(lo + l->nv - 1) % l->nv][1] ? (lo + 1) % l->nv : (lo + l->nv - 1) % l->nv;
				for (j = 0; j < 3; j++)
					p[j] = l->c[lo][j] + (l->c[lo2][j] - l->c[lo][j]) * u + n[j] * 1.5f;
				p[1] += 0.5f;
			}
			pt_lava_puff(p);
		}
	}
}

/* Particles stay on their side of the walls: each remembers its cube and goes out when it
 * would leave through anything solid. */
static float pt_seg_cached_p[3];

static void pt_to_vec(vms_vector *v, const float p[3])
{
	v->x = (fix)(p[0] * 65536.0f);
	v->y = (fix)(p[1] * 65536.0f);
	v->z = (fix)(p[2] * 65536.0f);
}

static int pt_find_seg(const float p[3])
{
	vms_vector v;

	if (pt_seg_cached >= 0 && !memcmp(p, pt_seg_cached_p, sizeof(pt_seg_cached_p)))
		return pt_seg_cached; /* a burst: many particles from one point */
	pt_to_vec(&v, p);
	pt_seg_cached = find_point_seg(&v, pt_seg_hint <= Highest_segment_index ? pt_seg_hint : 0);
	if (pt_seg_cached >= 0)
		pt_seg_hint = pt_seg_cached;
	memcpy(pt_seg_cached_p, p, sizeof(pt_seg_cached_p));
	return pt_seg_cached;
}

static int pt_hit_wall(pt_particle *s)
{
	vms_vector v;
	int hop, side;

	pt_to_vec(&v, s->p);
	for (hop = 0; hop < 4; hop++)
	{
		segmasks m = get_seg_masks(&v, s->seg, 0, __FILE__, __LINE__);

		if (!m.centermask)
			return 0;
		for (side = 0; side < 6; side++)
			if ((m.centermask & (1 << side)) && (WALL_IS_DOORWAY(&Segments[s->seg], side) & WID_FLY_FLAG))
				break;
		if (side == 6)
			return 1;
		s->seg = Segments[s->seg].children[side];
	}
	return 0;
}

void ogl_particles_update(double now)
{
	float dt;
	int i;
	if (!ogl_particles_enabled())
	{
		ogl_particles_clear();
		pt_last = now;
		return;
	}
	if (pt_last < 0 || now < pt_last || now - pt_last > 1.0)
	{
		/* a new level, a restored game, a long pause: start over */
		if (pt_last >= 0 && (now < pt_last || now - pt_last > 1.0))
			ogl_particles_clear();
		pt_last = now;
		return;
	}
	dt = (float)(now - pt_last);
	pt_last = now;
	pt_now = now;
	if (dt <= 0)
		return;
	pt_lava_puffs = 0;
	for (i = 0; i < pt_n; )
	{
		pt_particle *s = &pt[i];
		float f;
		s->age += dt;
		if (s->age >= s->life)
		{
			pt[i] = pt[--pt_n];
			continue;
		}
		if (s->lava)
			pt_lava_puffs++;
		f = expf(-s->drag * dt);
		if (!s->placed)
		{
			s->seg = pt_find_seg(s->p);
			s->placed = 1;
		}
		s->v[0] *= f; s->v[1] *= f; s->v[2] *= f;
		s->p[0] += s->v[0] * dt; s->p[1] += s->v[1] * dt; s->p[2] += s->v[2] * dt;
		if (!s->thru && s->seg >= 0 && s->seg <= Highest_segment_index && pt_hit_wall(s))
		{
			pt[i] = pt[--pt_n];
			continue;
		}
		s->size += s->grow * dt;
		i++;
	}
	pt_lava_emit(dt);
	for (i = 0; i < pt_naura; )
	{
		if (now - pt_auras[i].when > 0.06) // the bolt is gone
		{
			pt_auras[i] = pt_auras[--pt_naura];
			continue;
		}
		i++;
	}
	for (i = 0; i < pt_ngoo; )
	{
		pt_goos[i].age += dt;
		if (pt_goos[i].age >= pt_goos[i].life)
		{
			pt_goos[i] = pt_goos[--pt_ngoo];
			continue;
		}
		i++;
	}
	for (i = 0; i < pt_nring; )
	{
		pt_rings[i].age += dt;
		if (pt_rings[i].age >= pt_rings[i].life)
		{
			pt_rings[i] = pt_rings[--pt_nring];
			memcpy(pt_ring_col[i], pt_ring_col[pt_nring], sizeof(pt_ring_col[0]));
			continue;
		}
		i++;
	}
	for (i = 0; i < pt_nheat; )
	{
		pt_heats[i].age += dt;
		if (pt_heats[i].age >= pt_heats[i].life)
		{
			pt_heats[i] = pt_heats[--pt_nheat];
			continue;
		}
		i++;
	}
}

/* ------------------------------------------------------------------------------------------------ */
/* drawing */

static const char *pt_vs =
	"#version 330 core\n"
	"layout(location = 0) in vec3 a_pos;\n"
	"layout(location = 1) in vec2 a_uv;\n"
	"layout(location = 2) in vec4 a_col;\n"
	"layout(location = 3) in float a_kind;\n"
	"uniform mat4 u_mvp;\n"
	"out vec2 v_uv;\n"
	"out vec4 v_col;\n"
	"flat out float v_kind;\n"
	"void main() {\n"
	"  v_uv = a_uv; v_col = a_col; v_kind = a_kind;\n"
	"  gl_Position = u_mvp * vec4(a_pos, 1.0);\n"
	"}\n";

static const char *pt_fs =
	"#version 330 core\n"
	"in vec2 v_uv;\n"
	"in vec4 v_col;\n"
	"flat in float v_kind;\n"
	"out vec4 o;\n"
	"float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }\n"
	"float noise(vec2 p) {\n"
	"  vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);\n"
	"  return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);\n"
	"}\n"
	"void main() {\n"
	"  if (v_kind < 0.5) {\n"
	/* a streak: bright down its middle, tapering at both ends (additive, rgb is light) */
	"    float across = 1.0 - abs(v_uv.y * 2.0 - 1.0);\n"
	"    float along = smoothstep(0.0, 0.25, v_uv.x) * smoothstep(1.0, 0.6, v_uv.x);\n"
	"    o = vec4(v_col.rgb * (across * across * along), 0.0);\n"
	"  } else if (v_kind > 7.5) {\n"
	/* a tiny arc: a thin jagged white line with a violet-blue glow (col r: which zigzag) */
	"    float x = v_uv.x, y = v_uv.y * 2.0 - 1.0, seed = v_col.r;\n"
	"    float zig = (noise(vec2(x * 6.0 + seed, seed)) - 0.5) * 1.1 + (noise(vec2(x * 17.0, seed + 3.0)) - 0.5) * 0.5;\n"
	"    float ends = smoothstep(0.0, 0.2, x) * (1.0 - smoothstep(0.75, 1.0, x));\n"
	"    float dist = abs(y - zig * ends);\n"
	"    float line = 1.0 - smoothstep(0.03, 0.12, dist), glow = exp(-dist * dist * 18.0) * 0.45;\n"
	"    float al = clamp((line + glow) * ends, 0.0, 1.0);\n"
	"    if (al < 0.02) discard;\n"
	"    o = vec4(mix(vec3(0.50, 0.35, 1.0), vec3(1.1, 1.05, 1.3), line), al);\n"
	"  } else if (v_kind > 6.5) {\n"
	/* the fusion bolt's flame: spiny tongues licking out and back from a hot core (col: r time, g its own seed;
	 * uv.x runs from the tail to the nose) */
	"    vec2 p = vec2(v_uv.x * 3.2 - 2.2, v_uv.y * 2.0 - 1.0);\n"
	"    if (p.x < 0.0) p.x /= 2.2;\n"
	"    float r = length(p), t = v_col.r, seed = v_col.g * 19.0;\n"
	"    if (r >= 1.0) discard;\n"
	"    vec2 a = p / max(r, 0.001);\n"
	"    float n1 = noise(a * 5.0 + vec2(t * 9.0, seed)), n2 = noise(a * 13.0 + vec2(seed, -t * 14.0));\n"
	"    float edge = 0.38 + 0.55 * pow(n1, 2.0) + 0.30 * pow(n2, 3.0);\n"
	"    float flame = (1.0 - smoothstep(edge - 0.30, edge, r)) * (0.55 + 0.9 * noise(p * 6.0 + vec2(t * 11.0 + seed, 0.0)));\n"
	"    float core = 1.0 - smoothstep(0.10, 0.42, r);\n"
	"    vec3 c = mix(vec3(0.99, 0.20, 0.92), vec3(0.55, 0.05, 0.75), smoothstep(0.35, 0.9, r));\n"
	"    c = mix(c, vec3(1.0, 0.75, 1.0), core * 0.7);\n"
	"    o = vec4(c * 1.25, clamp(flame * 0.52 + core * 0.22, 0.0, 1.0));\n"
	"  } else if (v_kind > 5.5) {\n"
	/* a drop of the splat: a fat head and a thinning tail, pink at the skin, dark inside */
	"    vec2 d = v_uv * 2.0 - 1.0;\n"
	"    float wide = smoothstep(-1.0, 0.35, d.x);\n"
	"    float r = d.x > 0.35 ? length(vec2((d.x - 0.35) / 0.65, d.y)) : abs(d.y) / max(wide, 0.001);\n"
	"    if (r >= 1.0) discard;\n"
	"    vec3 c = mix(vec3(0.55, 0.19, 0.52), vec3(0.99, 0.33, 0.94), smoothstep(0.35, 0.75, r));\n"
	"    o = vec4(c, 0.95 * (1.0 - smoothstep(0.85, 1.0, r)));\n"
	"  } else if (v_kind > 4.5) {\n"
	/* the fusion wall hit, facing the eye (col: r its age 0..1, g a seed): ten stages blended one into the next.
	 * Lengths are in explosion sizes; the quad reaches 0.7 of one each way */
	"    vec2 d = (v_uv * 2.0 - 1.0) * 0.7;\n"
	"    float f = clamp(v_col.r, 0.0, 0.999) * 10.0, seed = v_col.g * 31.0;\n"
	"    int i = int(f), j = min(i + 1, 9);\n"
	"    float k = fract(f);\n"
	/* rim: radius, width, strength, purple (0 grey), broken */
	"    const float R[10] = float[10](0.12, 0.19, 0.20, 0.24, 0.23, 0.28, 0.29, 0.29, 0.30, 0.56);\n"
	"    const float W[10] = float[10](0.022, 0.028, 0.016, 0.020, 0.012, 0.034, 0.024, 0.024, 0.018, 0.022);\n"
	"    const float A[10] = float[10](0.75, 0.70, 0.80, 0.80, 0.85, 1.00, 0.65, 0.80, 0.25, 0.90);\n"
	"    const float P[10] = float[10](0.20, 0.25, 0.10, 0.15, 0.90, 1.00, 0.35, 0.60, 0.20, 1.00);\n"
	"    const float G[10] = float[10](0.10, 0.10, 0.15, 0.50, 0.50, 0.05, 0.25, 0.55, 0.65, 0.42);\n"
	/* core: radius, strength, white; pale: how full the bubble is */
	"    const float C[10] = float[10](0.095, 0.155, 0.095, 0.075, 0.070, 0.270, 0.260, 0.110, 0.060, 0.010);\n"
	"    const float CA[10] = float[10](1.00, 1.00, 0.90, 0.90, 0.70, 0.95, 0.45, 0.75, 0.15, 0.00);\n"
	"    const float CW[10] = float[10](0.00, 0.20, 0.10, 0.10, 0.20, 0.85, 0.90, 0.50, 0.90, 0.00);\n"
	"    const float F[10] = float[10](0.00, 0.00, 0.25, 0.00, 0.00, 0.30, 0.40, 0.10, 0.00, 0.00);\n"
	"    float r = length(d);\n"
	"    vec2 a = d / max(r, 0.001);\n"
	"    float rag = (noise(a * 7.0 + seed) - 0.5) * 0.10 + (noise(a * 19.0 - seed + f) - 0.5) * 0.07;\n"
	"    float rr = r * (1.0 + rag);\n"
	"    vec3 violet = vec3(0.45, 0.10, 0.75), lilac = vec3(0.68, 0.50, 1.0), grey = vec3(0.55, 0.53, 0.62);\n"
	"    float x = (rr - mix(R[i], R[j], k)) / mix(W[i], W[j], k);\n"
	"    float gap = mix(G[i], G[j], k);\n"
	"    float n = 0.65 * noise(a * 4.0 + seed * 2.0 + f * 0.35) + 0.35 * noise(a * 11.0 + seed);\n"
	"    float rim = exp(-x * x) * mix(A[i], A[j], k) * smoothstep(gap - 0.12, gap + 0.12, n);\n"
	"    vec3 rimc = mix(grey, violet, mix(P[i], P[j], k));\n"
	"    rimc = mix(rimc, lilac, noise(d * 40.0 + seed) * 0.5);\n"
	"    float cr = mix(C[i], C[j], k);\n"
	"    float cn = r + (noise(d * 22.0 + seed + f * 0.6) - 0.5) * 0.06;\n"
	"    float core = (1.0 - smoothstep(cr * 0.55, cr * 1.15, cn)) * mix(CA[i], CA[j], k);\n"
	"    float speck = smoothstep(0.55, 0.75, noise(d * 28.0 - seed + f * 0.8));\n"
	"    vec3 corec = mix(mix(violet, lilac, 1.0 - smoothstep(0.0, cr, r)), vec3(0.97, 0.95, 1.0), mix(CW[i], CW[j], k));\n"
	"    corec = mix(corec, violet, speck * 0.75);\n"
	"    float fill = mix(F[i], F[j], k) * (1.0 - smoothstep(mix(R[i], R[j], k) - 0.03, mix(R[i], R[j], k), rr)) * (0.4 + noise(d * 18.0 + seed + f));\n"
	"    vec3 fillc = mix(vec3(0.93, 0.92, 0.97), violet, speck * 0.6);\n"
	/* the spiky grey fringe of the first two stages */
	"    float spikes = pow(noise(a * 16.0 + seed), 3.0) * (1.0 - smoothstep(1.0, 2.5, f));\n"
	"    float x2 = (r - mix(R[i], R[j], k) - 0.015) / 0.025;\n"
	"    float sp = exp(-x2 * x2) * spikes * 1.6;\n"
	"    float al = clamp(fill, 0.0, 1.0);\n"
	"    vec3 c = fillc;\n"
	"    float s = clamp(sp, 0.0, 1.0);\n"
	"    c = mix(c, grey, s / max(s + al * (1.0 - s), 0.001)); al = s + al * (1.0 - s);\n"
	"    rim = clamp(rim, 0.0, 1.0);\n"
	/* a faint glow round the rim and the core, only as strong as the part it belongs to */
	"    float hr = exp(-x * x / 16.0) * mix(A[i], A[j], k) * smoothstep(gap - 0.12, gap + 0.12, n) * 0.18;\n"
	"    float hc = exp(-r * r / max(cr * cr * 3.0, 0.0001)) * mix(CA[i], CA[j], k) * 0.15;\n"
	"    float h = hr + hc * (1.0 - hr);\n"
	"    c = mix(c, violet * 1.4, h / max(h + al * (1.0 - h), 0.001)); al = h + al * (1.0 - h);\n"
	"    corec *= 1.2; rimc *= 1.2;\n"
	"    c = mix(c, corec, clamp(core / max(core + al * (1.0 - core), 0.001), 0.0, 1.0)); al = core + al * (1.0 - core);\n"
	"    c = mix(c, rimc, rim / max(rim + al * (1.0 - rim), 0.001)); al = rim + al * (1.0 - rim);\n"
	"    al *= 1.0 - smoothstep(0.9, 1.0, v_col.r);\n"
	"    if (al < 0.01) discard;\n"
	"    o = vec4(c, al);\n"
	"  } else if (v_kind > 3.5) {\n"
	/* a shockwave ring: a soft band at the rim, orange outside and pale inside, hazy and a little uneven */
	"    vec2 d = v_uv * 2.0 - 1.0;\n"
	"    float r = length(d);\n"
	"    if (r >= 1.0) discard;\n"
	"    float x = (r - 0.82) / 0.09;\n"
	"    float band = exp(-x * x) + 0.12 * smoothstep(0.45, 0.82, r) * step(r, 0.82);\n"
	"    band *= 0.8 + 0.4 * noise(v_uv * 24.0);\n"
	"    bool warm = v_col.r > v_col.b;\n"
	"    vec3 inner = warm ? vec3(0.95, 0.82, 0.48) : mix(v_col.rgb, vec3(0.85, 0.9, 0.85), 0.75);\n"
	"    if (warm) inner = vec3(0.89, 0.80, 0.67);\n"
	"    vec3 c = mix(inner, warm ? vec3(1.0, 0.48, 0.14) : v_col.rgb, smoothstep(0.76, 0.93, r));\n"
	/* inside the big ring: faint wavy streaks running out from the middle (v_col.g is the ring's age here) */
	"    if (warm && r < 0.78) {\n"
	"      vec2 a = d / max(r, 0.001);\n"
	"      float bend = (noise(a * 2.5 + r * 5.0 - v_col.g * 2.0) - 0.5) * 0.55;\n"
	"      vec2 b = mat2(cos(bend), sin(bend), -sin(bend), cos(bend)) * a;\n"
	"      float ray = noise(b * 9.0 + 4.0);\n"
	"      float s = smoothstep(0.52, 0.85, ray) * smoothstep(0.18, 0.48, r) * (1.0 - smoothstep(0.58, 0.78, r)) * 0.55;\n"
	"      c = mix(c, vec3(0.62, 0.28, 0.07), s / max(band + s, 0.001));\n"
	"      band = clamp(band + s, 0.0, 1.0);\n"
	"    }\n"
	"    if (!warm) c = mix(vec3(0.55, 0.19, 0.52), vec3(0.99, 0.33, 0.94) * 1.3, smoothstep(0.74, 0.86, r));\n"
	"    o = vec4(c, clamp(band * v_col.a, 0.0, 1.0));\n"
	"  } else if (v_kind > 1.5) {\n"
	/* an engine glow: a hot yellow core fading through orange to a deep red rim, a little ragged like a fireball */
	"    vec2 d = v_uv * 2.0 - 1.0;\n"
	"    float r = dot(d, d);\n"
	"    if (r >= 1.0) discard;\n"
	"    float ball = pow(1.0 - r, 1.5) * (0.75 + 0.5 * noise(v_uv * 5.0 + v_col.a * 3.0));\n"
	"    vec3 c = mix(vec3(1.0, 0.22, 0.02), vec3(1.0, 0.8, 0.28), smoothstep(0.75, 0.05, r));\n"
	"    if (v_kind > 2.5) c *= v_col.r;\n"
	"    o = vec4(c, clamp(ball * v_col.a * 1.1, 0.0, 1.0));\n"
	"  } else {\n"
	/* a smoke puff: soft and round, broken up a little (alpha blended) */
	"    vec2 d = v_uv * 2.0 - 1.0;\n"
	"    float r = dot(d, d);\n"
	"    if (r >= 1.0) discard;\n"
	"    float puff = (1.0 - r) * (1.0 - r);\n"
	"    puff *= 0.6 + 0.6 * noise(v_uv * 4.0 + v_col.a * 3.0);\n"
	"    o = vec4(v_col.rgb, clamp(puff * v_col.a * 0.9, 0.0, 1.0));\n"
	"  }\n"
	"}\n";

static int pt_ready(void)
{
	GLuint vs, fs;
	GLint ok = 0, prev_buf = 0;
	char log[1024];
	if (pt_broken)
		return 0;
	{
		static unsigned gen;
		extern unsigned ogl_context_gen; // ogl_gx.c
		if (pt_prog && gen == ogl_context_gen)
			return 1;
		gen = ogl_context_gen;
	}
	vs = glCreateShader(GL_VERTEX_SHADER);
	fs = glCreateShader(GL_FRAGMENT_SHADER);
	glShaderSource(vs, 1, &pt_vs, NULL);
	glShaderSource(fs, 1, &pt_fs, NULL);
	glCompileShader(vs);
	glCompileShader(fs);
	pt_prog = glCreateProgram();
	glAttachShader(pt_prog, vs);
	glAttachShader(pt_prog, fs);
	glLinkProgram(pt_prog);
	glDeleteShader(vs);
	glDeleteShader(fs);
	glGetProgramiv(pt_prog, GL_LINK_STATUS, &ok);
	if (!ok)
	{
		glGetProgramInfoLog(pt_prog, sizeof(log), NULL, log);
		con_printf(CON_URGENT, "Enhanced Explosions: off (the shader didn't build: %s)\n", log);
		glDeleteProgram(pt_prog);
		pt_prog = 0;
		pt_broken = 1;
		return 0;
	}
	glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_buf);
	glGenVertexArrays(1, &pt_vao);
	glGenBuffers(1, &pt_vbo);
	glBindVertexArray(pt_vao);
	glBindBuffer(GL_ARRAY_BUFFER, pt_vbo);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 10 * sizeof(float), (const void *)0);
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 10 * sizeof(float), (const void *)(3 * sizeof(float)));
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 10 * sizeof(float), (const void *)(5 * sizeof(float)));
	glEnableVertexAttribArray(3);
	glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, 10 * sizeof(float), (const void *)(9 * sizeof(float)));
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_buf);
	return 1;
}

/* world to the view space the game sends vertices in (x, y, -z; View_matrix carries the scale) */
static void pt_to_view(const float w[3], float o[3])
{
	float d0 = w[0] - f2fl(View_position.x), d1 = w[1] - f2fl(View_position.y), d2 = w[2] - f2fl(View_position.z);
	o[0] = d0 * f2fl(View_matrix.rvec.x) + d1 * f2fl(View_matrix.rvec.y) + d2 * f2fl(View_matrix.rvec.z);
	o[1] = d0 * f2fl(View_matrix.uvec.x) + d1 * f2fl(View_matrix.uvec.y) + d2 * f2fl(View_matrix.uvec.z);
	o[2] = -(d0 * f2fl(View_matrix.fvec.x) + d1 * f2fl(View_matrix.fvec.y) + d2 * f2fl(View_matrix.fvec.z));
}

static int pt_nopush;   /* engine glows stay where they are, so the ship's hull hides what is behind it */

static float *pt_quad(float *v, const float c[4][3], const float col[4], float kind)
{
	static const int order[6] = { 0, 1, 2, 0, 2, 3 };
	static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
	int i;
	/* A flat quad sits on the surface it hit, so a door frame or grate in front of it cuts part of it away. Pull it
	 * toward the eye by its size, at least 3 units, as the sprites in ogl.c do (it keeps its place on the screen). */
	float zf = -(c[0][2] + c[1][2] + c[2][2] + c[3][2]) * 0.25f;
	float size = fabsf(c[2][0] - c[0][0]), h = fabsf(c[2][1] - c[0][1]);
	float push, s;
	if (h > size) size = h;
	push = size > 3.0f ? size : 3.0f;
	if (pt_nopush == 2)
		push = size * 0.15f; /* the fixed engine disc: pulled a little toward the eye (it was its whole size, which let it show through the hull from the front) so the fan at its own spot cannot clip it */
	s = zf > push * 1.5f && pt_nopush != 1 ? (zf - push) / zf : 1.0f;
	for (i = 0; i < 6; i++)
	{
		int k = order[i];
		v[0] = c[k][0] * s; v[1] = c[k][1] * s; v[2] = c[k][2] * s;
		v[3] = uv[k][0]; v[4] = uv[k][1];
		v[5] = col[0]; v[6] = col[1]; v[7] = col[2]; v[8] = col[3];
		v[9] = kind;
		v += 10;
	}
	return v;
}

static int pt_cmp_depth(const void *a, const void *b)
{
	float za = ((const float *)a)[0], zb = ((const float *)b)[0];
	return za < zb ? -1 : za > zb;   /* farthest (most negative z) first */
}

static void mat4_mul(float *o, const float *a, const float *b)
{
	int r, c;
	for (c = 0; c < 4; c++)
		for (r = 0; r < 4; r++)
			o[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
}

void ogl_particles_draw(void)
{
	float proj[16], mv[16], mvp[16];
	const float sx = f2fl(Matrix_scale.x), sy = f2fl(Matrix_scale.y);
	const float kx = sx != 0 ? 1.0f / sx : 1, ky = sy != 0 ? 1.0f / sy : 1; /* undo the scale in the axes for sizes */
	GLint prev_prog = 0, prev_buf = 0, vp[4];
	GLboolean depth_on, blend_on, cull_on, dmask;
	GLint bsrc = GL_ONE, bdst = GL_ZERO;
	float *v, (*smoke_order)[2] = NULL;
	int i, pass, n_smoke = 0, n_glow = 0, n_eng = 0, n_disc = 0, n_ring = 0, n_goo = 0, n_aura = 0, n_verts;

	if ((!ogl_particles_enabled() && !pt_neng) || (!pt_n && !pt_nheat && !pt_nring && !pt_ngoo && !pt_naura && !pt_neng) || !pt_ready())
	{
		pt_neng = 0;
		return;
	}

	glGetFloatv(GL_PROJECTION_MATRIX, proj);
	glGetFloatv(GL_MODELVIEW_MATRIX, mv);
	mat4_mul(mvp, proj, mv);
	glGetIntegerv(GL_VIEWPORT, vp);

	/* heat shimmer: where the fresh blasts are on the screen */
	for (i = 0; i < pt_nheat; i++)
	{
		const pt_heat *h = &pt_heats[i];
		float e[3], c[4], edge[4], r;
		int k;
		pt_to_view(h->p, e);
		for (k = 0; k < 4; k++)
		{
			c[k] = mvp[k] * e[0] + mvp[4 + k] * e[1] + mvp[8 + k] * e[2] + mvp[12 + k];
			edge[k] = mvp[k] * (e[0] + h->radius * sx) + mvp[4 + k] * e[1] + mvp[8 + k] * e[2] + mvp[12 + k];
		}
		if (c[3] <= 0.5f)
			continue;
		r = fabsf(edge[0] / edge[3] - c[0] / c[3]) * 0.5f * vp[2];
		{
			float t = h->age / h->life;
			ogl_fx_heat_add(vp[0] + (c[0] / c[3] * 0.5f + 0.5f) * vp[2], vp[1] + (c[1] / c[3] * 0.5f + 0.5f) * vp[3], r,
				(1.0f - t) * (1.0f - t) * (t < 0.1f ? t / 0.1f : 1.0f));
		}
	}

	if (!pt_n && !pt_nring && !pt_ngoo && !pt_naura && !pt_neng)
		return;
	if (pt_verts_cap < (pt_n + pt_neng * 2 + PT_RING_MAX + PT_HIT_MAX + PT_AURA_MAX) * 60)
	{
		float *nv = (float *)realloc(pt_verts, sizeof(float) * (pt_n + pt_neng * 2 + PT_RING_MAX + PT_HIT_MAX + PT_AURA_MAX) * 60);
		if (!nv)
		{
			pt_neng = 0;
			return;
		}
		pt_verts = nv;
		pt_verts_cap = (pt_n + pt_neng * 2 + PT_RING_MAX + PT_HIT_MAX + PT_AURA_MAX) * 60;
	}
	smoke_order = (float (*)[2])malloc(sizeof(float) * 2 * (pt_n + 1));
	if (!smoke_order)
	{
		pt_neng = 0;
		return;
	}

	/* smoke first (back to front), then the glowing streaks */
	for (i = 0; i < pt_n; i++)
		if (pt[i].kind == PT_SMOKE && pt[i].thru == pt_thru_pass)
		{
			float e[3];
			pt_to_view(pt[i].p, e);
			smoke_order[n_smoke][0] = e[2];
			smoke_order[n_smoke][1] = (float)i;
			n_smoke++;
		}
	qsort(smoke_order, n_smoke, sizeof(smoke_order[0]), pt_cmp_depth);
	v = pt_verts;
	for (i = 0; i < n_smoke; i++)
	{
		const pt_particle *s = &pt[(int)smoke_order[i][1]];
		float e[3], q[4][3], col[4], t = s->age / s->life, a, warm;
		pt_to_view(s->p, e);
		q[0][0] = e[0] - s->size * sx; q[0][1] = e[1] - s->size * sy; q[0][2] = e[2];
		q[1][0] = e[0] + s->size * sx; q[1][1] = e[1] - s->size * sy; q[1][2] = e[2];
		q[2][0] = e[0] + s->size * sx; q[2][1] = e[1] + s->size * sy; q[2][2] = e[2];
		q[3][0] = e[0] - s->size * sx; q[3][1] = e[1] + s->size * sy; q[3][2] = e[2];
		/* lit orange by the blast at first, then dark grey; fades in fast, out slowly */
		warm = t < 0.15f ? 1.0f - t / 0.15f : 0.0f;
		a = (t < 0.08f ? t / 0.08f : 1.0f) * (1.0f - t) * s->alpha;
		if (s->lava)
		{
			/* lava haze: glows orange low down, cools as it rises; fades in slowly */
			warm = 0.45f * (1.0f - t);
			a = (t < 0.2f ? t / 0.2f : 1.0f) * (1.0f - t) * s->alpha;
		}
		col[0] = s->shade + warm * 0.9f;
		col[1] = s->shade + warm * 0.45f;
		col[2] = s->shade + warm * 0.15f;
		if (s->tinted == 2)
		{
			/* a coloured blast's smoke: lit in the weapon's colour at first, then grey */
			col[0] = s->shade + warm * s->tint[0] * 0.9f;
			col[1] = s->shade + warm * s->tint[1] * 0.9f;
			col[2] = s->shade + warm * s->tint[2] * 0.9f;
		}
		else if (s->tinted)
		{
			/* a missile's own colour at the head of its trail, cooling to pale grey behind */
			float k = 1.0f - t, g = 0.4f * (1.0f - k); /* no grey at the head: a crisp colour */
			col[0] = s->tint[0] * k + g;
			col[1] = s->tint[1] * k + g;
			col[2] = s->tint[2] * k + g;
			if (col[0] > 1.0f) col[0] = 1.0f;
			if (col[1] > 1.0f) col[1] = 1.0f;
			if (col[2] > 1.0f) col[2] = 1.0f;
		}
		col[3] = a;
		if (s->drop == 2)
		{
			float dx = cosf(s->shade), dy = sinf(s->shade), w = s->size;
			int j;
			for (j = 0; j < 4; j++)
			{
				float al = (j == 1 || j == 2) ? 1.0f : -1.0f, ac = (j >= 2) ? 0.5f : -0.5f;
				q[j][0] = e[0] + (dx * al - dy * ac) * w * sx;
				q[j][1] = e[1] + (dy * al + dx * ac) * w * sy;
				q[j][2] = e[2];
			}
			col[0] = pt_range(0.0f, 40.0f); /* a new zigzag every frame: it flickers */
			col[1] = col[2] = 0; col[3] = 1.0f;
		}
		else if (s->drop)
		{
			/* drawn out along the way it flies, like a thick raindrop; shrinks away at the end */
			float t2[3], e1[3], dx, dy, len, w = s->size * (t < 0.7f ? 1.0f : (1.0f - t) / 0.3f);
			int j;
			for (j = 0; j < 3; j++)
				t2[j] = s->p[j] - s->v[j] * 0.05f;
			pt_to_view(t2, e1);
			dx = (e[0] - e1[0]) * kx; dy = (e[1] - e1[1]) * ky;
			len = sqrtf(dx * dx + dy * dy);
			if (len < 1e-4f) { dx = 0; dy = 1; len = 1; }
			dx /= len; dy /= len;
			for (j = 0; j < 4; j++)
			{
				float al = (j == 1 || j == 2) ? 1.0f : -1.6f, ac = (j >= 2) ? 1.0f : -1.0f;
				q[j][0] = e[0] + (dx * al - dy * ac) * w * sx;
				q[j][1] = e[1] + (dy * al + dx * ac) * w * sy;
				q[j][2] = e[2];
			}
			col[3] = 1.0f;
		}
		v = pt_quad(v, (const float (*)[3])q, col, s->drop == 2 ? 8.0f : s->drop ? 6.0f : 1.0f);
	}
	for (i = 0; i < pt_n; i++)
	{
		const pt_particle *s = &pt[i];
		if (s->thru != pt_thru_pass)
			continue;
		float e0[3], e1[3], tail[3], dx, dy, len, nx, ny, w, q[4][3], col[4], t, heat, boost = 1.0f;
		float trail = s->kind == PT_SPARK ? 0.07f : 0.09f;
		if (s->kind == PT_SMOKE)
			continue;
		/* from where it is back along its path */
		tail[0] = s->p[0] - s->v[0] * trail;
		tail[1] = s->p[1] - s->v[1] * trail;
		tail[2] = s->p[2] - s->v[2] * trail;
		pt_to_view(s->p, e0);
		pt_to_view(tail, e1);
		w = s->size;
		dx = (e0[0] - e1[0]) * kx;
		dy = (e0[1] - e1[1]) * ky;
		len = sqrtf(dx * dx + dy * dy);
		if (len < 1e-4f)
		{
			/* coming straight at the eye: a dot */
			e1[0] = e0[0] - w * sx;
			e1[1] = e0[1];
			dx = w;
			dy = 0;
			len = w;
		}
		if (len < w * 2)
		{
			/* at least as long as it is wide: a slow one is a dot, not nothing */
			float k = w * 2 / len, m[3];
			int j;
			/* a spark flying at the eye shows as a short dot, which the streak shader (bright only along its middle)
			 * makes dim: the more head-on it is, the brighter it is drawn (up to 2.5 times) */
			boost = sqrtf(k) > 2.5f ? 2.5f : sqrtf(k);
			for (j = 0; j < 3; j++)
			{
				m[j] = 0.5f * (e0[j] + e1[j]);
				e0[j] = m[j] + (e0[j] - m[j]) * k;
				e1[j] = m[j] + (e1[j] - m[j]) * k;
			}
		}
		nx = -dy / len;
		ny = dx / len;
		q[0][0] = e1[0] - nx * w * sx; q[0][1] = e1[1] - ny * w * sy; q[0][2] = e1[2];
		q[1][0] = e0[0] - nx * w * sx; q[1][1] = e0[1] - ny * w * sy; q[1][2] = e0[2];
		q[2][0] = e0[0] + nx * w * sx; q[2][1] = e0[1] + ny * w * sy; q[2][2] = e0[2];
		q[3][0] = e1[0] + nx * w * sx; q[3][1] = e1[1] + ny * w * sy; q[3][2] = e1[2];
		/* white-hot, cooling through yellow and orange to a dull red (HDR: brighter than white) */
		t = s->age / s->life;
		heat = s->shade * (1.0f - t);
		col[0] = 1.3f * (0.35f + 0.65f * heat) * (1.0f - t * 0.5f);
		col[1] = 1.3f * heat * heat * 0.85f;
		col[2] = 1.3f * heat * heat * heat * 0.6f;
		if (s->tinted)
		{
			/* the weapon's colour: white-hot at first, then its own colour, then dim */
			float hh = heat * heat, fade = 1.0f - t * 0.5f, c;
			for (c = 0; c < 3; c++)
				col[(int)c] = 1.3f * (s->tint[(int)c] * (0.35f + 0.65f * heat) + (1.0f - s->tint[(int)c]) * hh * 0.5f) * fade;
		}
		if (s->kind == PT_EMBER)
		{
			col[0] *= 0.6f; col[1] *= 0.5f; col[2] *= 0.4f;
		}
		col[0] *= boost; col[1] *= boost; col[2] *= boost;
		col[3] = 1.0f;
		v = pt_quad(v, (const float (*)[3])q, col, 0.0f);
		n_glow++;
	}
	/* engine glows: soft additive discs at the ships' engines, fading in with thrust */
	for (pass = 0; pass < 2; pass++)
	for (i = 0; i < pt_neng; i++)
	{
		if (pt_eng[i].disc != pass)
			continue;
		if (pt_eng[i].disc)
		{
			static const float sg[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
			float dq[4][3], dcol[4], dlv = pt_eng[i].level, dr = pt_eng[i].size, w[3];
			int k, c, layer;
			/* two flat quads a little apart along the exhaust: from the side they are a thin band with real thickness, from behind
			 * they overlap, so the disc keeps one steady flat shape and never turns into something else */
			for (layer = 0; layer < 2; layer++)
			{
				for (k = 0; k < 4; k++)
				{
					for (c = 0; c < 3; c++)
						w[c] = pt_eng[i].p[c] + pt_eng[i].off[c] * layer + pt_eng[i].right[c] * sg[k][0] * dr + pt_eng[i].up[c] * sg[k][1] * dr;
					pt_to_view(w, dq[k]);
				}
				dcol[0] = 1.0f; dcol[1] = 1.0f; dcol[2] = 1.0f;   /* as bright as the camera-facing glow (it was 0.7, too dark) */
				dcol[3] = (0.55f + 0.45f * dlv) * 0.85f * (dlv < 0.3f ? dlv / 0.3f : 1.0f); /* fades in from nothing over the first part, no jump */ /* 15% more see-through, as the two glows are layered */   /* more solid: it covers what is behind it */
				pt_nopush = 2;
				v = pt_quad(v, (const float (*)[3])dq, dcol, 3.0f);
				pt_nopush = 0;
				n_disc++;
			}
			continue;
		}
		{
		float e[3], e2[3], p2[3], q[4][3], col[4], lv = pt_eng[i].level, r = pt_eng[i].size * (0.7f + 0.5f * lv);
		float tx, ty, dl, dn, ux = 1, uy = 0, s = 0, len, cx, cy, ax, ay, bx, by;
		pt_to_view(pt_eng[i].p, e);
		/* which way the exhaust points on the screen: a point one unit out of the engine, seen from here */
		p2[0] = pt_eng[i].p[0] + pt_eng[i].back[0]; p2[1] = pt_eng[i].p[1] + pt_eng[i].back[1]; p2[2] = pt_eng[i].p[2] + pt_eng[i].back[2];
		pt_to_view(p2, e2);
		tx = (e2[0] - e[0]) * kx; ty = (e2[1] - e[1]) * ky;
		dl = sqrtf(tx * tx + ty * ty);
		dn = sqrtf(dl * dl + (e2[2] - e[2]) * (e2[2] - e[2]));
		if (dl > 1e-5f && dn > 1e-5f) { ux = tx / dl; uy = ty / dl; s = dl / dn; }   /* s: 0 looking along the exhaust, 1 from the side */
		/* a round glow from behind, trailing out of the engine as the view turns to the side, longer the harder it burns */
		len = r; /* round from every angle: no trail (the stretch along the exhaust was 1.0 + 1.2 * s * lv) */
		cx = e[0] + ux * (len - r) * sx; cy = e[1] + uy * (len - r) * sy;
		ax = ux * len * sx; ay = uy * len * sy; bx = -uy * r * sx; by = ux * r * sy;
		q[0][0] = cx - ax - bx; q[0][1] = cy - ay - by; q[0][2] = e[2];
		q[1][0] = cx + ax - bx; q[1][1] = cy + ay - by; q[1][2] = e[2];
		q[2][0] = cx + ax + bx; q[2][1] = cy + ay + by; q[2][2] = e[2];
		q[3][0] = cx - ax + bx; q[3][1] = cy - ay + by; q[3][2] = e[2];
		col[0] = 1.0f; col[1] = 0.32f + 0.2f * lv; col[2] = 0.1f + 0.12f * lv;   /* red-orange, a little lighter as it burns harder */
		col[3] = lv * sqrtf(lv) * 0.77f; /* 15% more see-through than 0.9, as the two glows are layered */
		pt_nopush = 1;
		v = pt_quad(v, (const float (*)[3])q, col, 2.0f);
		pt_nopush = 0;
		n_eng++;
		}
	}
	/* shockwave rings, facing the eye: fast out of the blast, slowing and fading */
	for (i = 0; i < pt_nring && !pt_thru_pass; i++)
	{
		float e[3], q[4][3], col[4], t = pt_rings[i].age / pt_rings[i].life;
		float u = 1.0f - t; /* out and slowing, fading evenly to nothing */
		float r = pt_rings[i].radius * (0.15f + 0.85f * (1.0f - u * u));
		pt_to_view(pt_rings[i].p, e);
		q[0][0] = e[0] - r * sx; q[0][1] = e[1] - r * sy; q[0][2] = e[2];
		q[1][0] = e[0] + r * sx; q[1][1] = e[1] - r * sy; q[1][2] = e[2];
		q[2][0] = e[0] + r * sx; q[2][1] = e[1] + r * sy; q[2][2] = e[2];
		q[3][0] = e[0] - r * sx; q[3][1] = e[1] + r * sy; q[3][2] = e[2];
		memcpy(col, pt_ring_col[i], sizeof(pt_ring_col[0]));
		col[3] = 0.8f * (1.0f - t);
		if (col[0] > col[2])
			col[1] = t; /* the shader churns the flame by the ring's age */
		v = pt_quad(v, (const float (*)[3])q, col, 4.0f);
		n_ring++;
	}
	/* fusion wall hits, facing the eye */
	for (i = 0; i < pt_ngoo && !pt_thru_pass; i++)
	{
		float e[3], q[4][3], col[4], r = pt_goos[i].size * 0.7f;
		pt_to_view(pt_goos[i].p, e);
		q[0][0] = e[0] - r * sx; q[0][1] = e[1] - r * sy; q[0][2] = e[2];
		q[1][0] = e[0] + r * sx; q[1][1] = e[1] - r * sy; q[1][2] = e[2];
		q[2][0] = e[0] + r * sx; q[2][1] = e[1] + r * sy; q[2][2] = e[2];
		q[3][0] = e[0] - r * sx; q[3][1] = e[1] + r * sy; q[3][2] = e[2];
		col[0] = pt_goos[i].age / pt_goos[i].life; col[1] = pt_goos[i].seed; col[2] = 0; col[3] = 1.0f;
		v = pt_quad(v, (const float (*)[3])q, col, 5.0f);
		n_goo++;
	}
	/* fusion flames, round each bolt and drawn back along its flight */
	for (i = 0; i < pt_naura && !pt_thru_pass; i++)
	{
		float e[3], e1[3], tail[3], q[4][3], col[4], dx, dy, len, w = pt_auras[i].size;
		int j;
		for (j = 0; j < 3; j++)
			tail[j] = pt_auras[i].p[j] - pt_auras[i].f[j] * w;
		pt_to_view(pt_auras[i].p, e);
		pt_to_view(tail, e1);
		dx = (e[0] - e1[0]) * kx; dy = (e[1] - e1[1]) * ky;
		len = sqrtf(dx * dx + dy * dy);
		if (len < 1e-4f) { dx = 1; dy = 0; len = 1; } /* seen head on or from behind: round enough */
		dx /= len; dy /= len;
		for (j = 0; j < 4; j++)
		{
			float al = (j == 1 || j == 2) ? 1.0f : -2.2f, ac = (j >= 2) ? 1.0f : -1.0f;
			q[j][0] = e[0] + (dx * al - dy * ac) * w * sx;
			q[j][1] = e[1] + (dy * al + dx * ac) * w * sy;
			q[j][2] = e[2];
		}
		col[0] = (float)fmod(pt_now, 100.0); col[1] = (float)(pt_auras[i].objnum % 17) / 17.0f; col[2] = 0; col[3] = 1.0f;
		pt_nopush = 1;
		v = pt_quad(v, (const float (*)[3])q, col, 7.0f);
		pt_nopush = 0;
		n_aura++;
	}
	pt_neng = 0;
	free(smoke_order);
	n_verts = (int)((v - pt_verts) / 10);
	if (!n_verts)
		return;

	glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
	glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_buf);
	glGetIntegerv(GL_BLEND_SRC_RGB, &bsrc);
	glGetIntegerv(GL_BLEND_DST_RGB, &bdst);
	glGetBooleanv(GL_DEPTH_WRITEMASK, &dmask);
	depth_on = glIsEnabled(GL_DEPTH_TEST);
	blend_on = glIsEnabled(GL_BLEND);
	cull_on = glIsEnabled(GL_CULL_FACE);

	glUseProgram(pt_prog);
	glUniformMatrix4fv(glGetUniformLocation(pt_prog, "u_mvp"), 1, GL_FALSE, mvp);
	glBindVertexArray(pt_vao);
	glBindBuffer(GL_ARRAY_BUFFER, pt_vbo);
	glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(float) * 10 * n_verts, pt_verts, GL_STREAM_DRAW);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(pt_thru_pass ? GL_GREATER : GL_LEQUAL); /* the through-the-walls sparks: only where a wall is nearer */
	glDepthMask(GL_FALSE);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	if (n_smoke)
	{
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDrawArrays(GL_TRIANGLES, 0, n_smoke * 6);
	}
	if (n_glow)
	{
		glBlendFunc(GL_ONE, GL_ONE);
		glDrawArrays(GL_TRIANGLES, n_smoke * 6, n_glow * 6);
	}
	/* the flat discs first, then the camera-facing glows added on top, so the bright yellow centre of the glow is never covered */
	if (n_disc)
	{
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDrawArrays(GL_TRIANGLES, (n_smoke + n_glow + n_eng) * 6, n_disc * 6);
	}
	if (n_eng)
	{
		glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		glDrawArrays(GL_TRIANGLES, (n_smoke + n_glow) * 6, n_eng * 6);
	}
	if (n_ring)
	{
		glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		glDrawArrays(GL_TRIANGLES, (n_smoke + n_glow + n_eng + n_disc) * 6, n_ring * 6);
	}
	if (n_goo)
	{
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDrawArrays(GL_TRIANGLES, (n_smoke + n_glow + n_eng + n_disc + n_ring) * 6, n_goo * 6);
	}
	if (n_aura)
	{
		glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		glDrawArrays(GL_TRIANGLES, (n_smoke + n_glow + n_eng + n_disc + n_ring + n_goo) * 6, n_aura * 6);
	}
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_buf);
	glUseProgram((GLuint)prev_prog);
	glBlendFunc((GLenum)bsrc, (GLenum)bdst);
	if (!blend_on) glDisable(GL_BLEND);
	if (cull_on) glEnable(GL_CULL_FACE);
	if (!depth_on) glDisable(GL_DEPTH_TEST);
	glDepthMask(dmask);
	glDepthFunc(GL_LEQUAL); /* the through-walls pass leaves it GREATER */
}

/* Observer outline (shieldfx.c): a hit spark burst that shows through walls, and its draw pass (after the normal particles) */
void ogl_particles_explosion_thru(const float pos[3], float size)
{
	int first_new = pt_n, i;
	pt_spawn_thru = 1;
	ogl_particles_explosion(pos, size, OGL_PT_IMPACT, NULL);
	pt_spawn_thru = 0;
	for (i = first_new; i < pt_n; i++)
	{
		pt[i].life *= 7.0f;   /* they stick: long enough to look at, through a wall */
		pt[i].v[0] *= 0.2f; pt[i].v[1] *= 0.2f; pt[i].v[2] *= 0.2f; /* and hang near the hit */
		pt[i].size *= 1.6f;
	}
}

void ogl_particles_draw_thru(void)
{
	int i, any = 0, saved_eng = pt_neng, saved_heat = pt_nheat;
	for (i = 0; i < pt_n; i++)
		if (pt[i].thru) { any = 1; break; }
	if (!any)
		return;
	pt_neng = 0;
	pt_nheat = 0;
	pt_thru_pass = 1;
	ogl_particles_draw();
	pt_thru_pass = 0;
	pt_neng = saved_eng;
	pt_nheat = saved_heat;
}

int ogl_particles_count(void) { return pt_n; }

/* Level start: build the particle shader now, not at the first explosion (that stall was a visible hitch mid-fight) */
void ogl_particles_warm(void)
{
	if (ogl_particles_enabled())
		(void)pt_ready();
}
