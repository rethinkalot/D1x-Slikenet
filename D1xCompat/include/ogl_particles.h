/*
 * ogl_particles: Enhanced Explosions (Graphics Options > Enhanced Explosions).
 *
 *  - Sparks: white-hot streaks thrown out of every explosion and shot impact, cooling to orange
 *    and red as they slow down.
 *  - Debris: glowing embers from the bigger blasts, slower and longer lived than the sparks.
 *  - Smoke: soft dark puffs that billow out of a blast and drift and fade over a few seconds.
 *  - Heat shimmer: the air around a fresh blast ripples for a moment (with HDR on: it is done
 *    when the view is put on the screen, ogl_fx).
 *
 * Purely visual. Off where a netgame turns Enhanced Lighting Effects off.
 */

#ifndef _OGL_PARTICLES_H_
#define _OGL_PARTICLES_H_

#ifdef __cplusplus
extern "C" {
#endif

#define OGL_PT_IMPACT 1   /* a hit, not a blast: a small spray of sparks, whatever its size */
#define OGL_PT_QUIET  2   /* a light or monitor shot out: a few sparks only (no smoke, no shimmer) */
/* an explosion (fireball.c): world position, its size in world units, OGL_PT_ flags */
// a ring spreading from a blast or a hit: its colour, widest radius and seconds (fireball.c)
// the fusion wall hit, facing the eye: the explosion's size, and how many seconds its stages take
void ogl_particles_fusion_hit(const float pos[3], float size, float life);
// pink glowing motes left behind a fusion bolt in flight
void ogl_particles_fusion(int objnum, int signature, const float pos[3]);
// the spiny flame round a fusion bolt: where it is, which way it flies, its size (every frame it lives)
void ogl_particles_fusion_aura(int objnum, const float pos[3], const float fwd[3], float size);
void ogl_particles_ring(const float pos[3], float radius, float life, const float color[3]);
void ogl_particles_explosion(const float pos[3], float size, int flags, const float tint[3]); /* tint: the sparks' colour (strongest channel 1), or NULL for the usual hot orange */
/* a ship's afterburner (fireball.c drop_afterburner_blobs): a wisp of exhaust smoke left behind
   at pos (an engine), size the blob's size in world units */
void ogl_particles_trail(const float pos[3], float size);
/* a ship's engine glow, once per frame per ship while it is drawn: pos the engine in world units, size its radius,
   level 0..1 how hard the ship is thrusting (0 draws nothing) */
void ogl_particles_engine(const float pos[3], const float back[3], float size, float level);
void ogl_particles_engine_disc(const float pos[3], const float right[3], const float up[3], const float off[3], float radius, float level);
/* a missile in flight (once a frame): a thin smoke trail behind it */
void ogl_particles_missile(int objnum, int signature, const float pos[3], float size, const float tint[3]); /* tint: the trail's colour, or NULL for grey */
/* render_face: a lava face in view (id: segment * 6 + side; its corners in world units). Lava
   floors give off thin smoke over their surface, lava falls from their bottom edge (the pool) */
void ogl_particles_lava_face(int id, int nv, const float *xyz);
/* set by the game around an explosion that is a light or monitor shot out (collide.c) */
extern int ogl_particles_quiet;
/* once per frame, before the views draw: game time in seconds (stops while paused) */
void ogl_particles_update(double now);
/* in the 3D view, after the world and its objects */
void ogl_particles_draw(void);
/* forget them all (a new level, the option turned off) */
void ogl_particles_clear(void);
/* Enhanced Explosions is on and allowed */
int ogl_particles_enabled(void);

#ifdef __cplusplus
}
#endif

#endif
