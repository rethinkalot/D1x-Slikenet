#include <stdio.h>
#include <stddef.h>
#include <vector>
#include <tuple>
#include <map>
#include <algorithm>
#include <math.h>
#include <SDL.h>

#include "xdescent.h"
#include "carray.h"
#include "tga.h"
#include "ase.h"
#include "submodel.h"
#include "xmodel.h"
#include "xmodelnames.h"
extern "C" {
#include "internal.h"
#include "ogl_fx.h"
#include "../3d/globvars.h"
#undef FILENAME_LEN
#include "config.h"
#undef FILENAME_LEN
#include "polyobj.h"
#include "texmap.h"
#include "laser.h"
#include "powerup.h"
#include "gauss.h"
}

struct CGameFolders gameFolders;
struct CGameStates gameStates;

struct vert {
	CFloatVector3 pos;
	tTexCoord2f tex;
};

struct render_model {
	ASE::CModel m;
	int *bmvertofs;
	int *bmvertcount;
	struct vert *verts;
	int vertcount;
	GLuint *bmtex;
	GLuint vbo;
	int glloaded;
};

void *xmodels[NUM_XMODELS];

// return -1 on error
int xmodel_load_gl(void *model) {
	#ifdef WIN32
	static int glew_loaded;
	if (!glew_loaded) {
		glewExperimental = GL_TRUE; // core profile: load everything the driver has
		glewInit();
		while (glGetError() != GL_NO_ERROR)
			;
		glew_loaded = 1;
	}
	#endif

	render_model& rm = *(render_model *)model;
	int num_bitmaps = rm.m.m_textures.m_nBitmaps;
	glGenTextures(num_bitmaps, rm.bmtex);
	for (int i = 0; i < num_bitmaps; i++) {
		CBitmap& bm = rm.m.m_textures.m_bitmaps[i];
		if (!bm.Width() || (!rm.bmvertcount[i] && !bm.Team()))
			continue;
		glBindTexture(GL_TEXTURE_2D, rm.bmtex[i]);
		if (bm.BPP() == 4)
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA,
				bm.Width(), bm.Height(), 0, GL_RGBA, GL_UNSIGNED_BYTE,
				bm.Buffer());
		else
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB,
				bm.Width(), bm.Height(), 0, GL_RGB, GL_UNSIGNED_BYTE,
				bm.Buffer());
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glGenerateMipmap(GL_TEXTURE_2D);
		ogl_fx_texture_aniso();
	}

	glGenBuffers(1, &rm.vbo);

	glBindBuffer(GL_ARRAY_BUFFER, rm.vbo);
	glBufferData(GL_ARRAY_BUFFER, rm.vertcount * sizeof(rm.verts[0]), rm.verts, GL_STATIC_DRAW);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	rm.glloaded = 1;
	return 0;
}

void xmodel_free_gl(void *model) {
	render_model& rm = *(render_model *)model;
	if (!rm.glloaded)
		return;
	glDeleteTextures(rm.m.m_textures.m_nBitmaps, rm.bmtex);
	memset(rm.bmtex, 0, rm.m.m_textures.m_nBitmaps * sizeof(rm.bmtex[0]));
	glDeleteBuffers(1, &rm.vbo);
	rm.vbo = 0;
	rm.glloaded = 0;
}

void xmodel_free(void *model) {
	render_model* rmp = (render_model *)model;
	render_model& rm = *rmp;
	xmodel_free_gl(model);
	delete[] rm.verts;
	delete[] rm.bmvertcount;
	delete[] rm.bmvertofs;
	delete[] rm.bmtex;
	delete rmp;
}

// return NULL on error
void *xmodel_load(const char *filename) {
	render_model* rmp = new render_model();
	render_model& rm = *rmp;
	ASE::CModel& m = rm.m;
	int ret = m.Read(filename, 0, 0);
	if (!ret) {
		delete rmp;
		return NULL;
	}
	rm.glloaded = 0;
	int num_bitmaps = m.m_textures.m_nBitmaps;
	for (int i = 0; i < num_bitmaps; i++) {
		CBitmap& bm = m.m_textures.m_bitmaps[i];
		uint8_t *data = bm.Buffer();
		if (!data || bm.BPP() != 3)
			continue;
		int size = bm.Size();
		for (int j = 0; j < size; j += 3) {
			uint8_t x = data[j];
			data[j] = data[j + 2];
			data[j + 2] = x;
		}
	}
	int *bmvertcount = rm.bmvertcount = new int[num_bitmaps]();
	int i, v;
	ASE::CSubModel *sm;
	for (sm = m.m_subModels, i = 0; sm; sm = sm->m_next, i++) {
		if (ExcludeSubModel(sm, 0, -1, 0, 0))
			continue;
		for (int f = 0; f < sm->m_nFaces; f++)
			bmvertcount[sm->/*m_faces[f].*/m_nBitmap]+=3;
	}

	int *bmvertofs = rm.bmvertofs = new int[num_bitmaps]();
	v = 0;
	for (int i = 0; i < num_bitmaps; i++) {
		bmvertofs[i] = v;
		v += bmvertcount[i];
	}
	int vertcount = rm.vertcount = v;

	int *bmvertpos = new int[num_bitmaps]();
	memcpy(bmvertpos, rm.bmvertofs, num_bitmaps * sizeof(int));

	vert *verts = rm.verts = new vert[vertcount];
	for (sm = m.m_subModels; sm; sm = sm->m_next) {
		if (ExcludeSubModel(sm, 0, -1, 0, 0))
			continue;
		int hastex = sm->m_nTexCoord;
		CFloatVector3 ofs = sm->m_vOffset;
		for (int fi = 0; fi < sm->m_nFaces; fi++) {
			ASE::CFace& f = sm->m_faces[fi];
			int bm = sm->m_nBitmap, v = bmvertpos[bm];
			for (int j = 0; j < 3; j++) {
				verts[v + j].pos = sm->m_vertices[f.m_nVerts[j]].m_vertex + ofs;
				if (hastex)
					verts[v + j].tex = sm->m_texCoord[f.m_nTexCoord[j]];
			}
			bmvertpos[bm] += 3;
		}
	}
	delete[] bmvertpos;

	rm.bmtex = new GLuint[num_bitmaps]();
	rm.vbo = 0;

	return rmp;
}

// Observer outline (see ogl.c, ogl_xray_begin): the ship drawn as one flat colour, red where it was hit lately.
// The hits arrive in world space; the vertices are in the model's own space.
extern "C" int ogl_xray_flat;
extern "C" int ogl_xray_style;
extern "C" int ogl_xray_skin;
extern "C" int ogl_xray_redrawing;
extern "C" void ogl_xray_get(float rgba[4], int *n, float hit[][4]);
static float xray_mhit[4][4];
static int xray_nmhit;

static float xray_cam[3]; // the camera, in the model's own space (set by xmodel_show_at)
static float xray_zrow[4]; // a model point's eye-space depth: z = row . (x, y, z, 1) (set by xmodel_show_at)

// The colour of one of the ship's own colour skins (xpyrocolor0..8): the average of its coloured pixels (cached)
static bool xray_bitmap_colour(CBitmap& bm, float out[3]) {
	static std::map<CBitmap *, std::vector<float> > cache;
	std::map<CBitmap *, std::vector<float> >::iterator it = cache.find(&bm);
	if (it == cache.end()) {
		std::vector<float> c(4, 0.0f); // r, g, b, ok
		const uint8_t *px = bm.Buffer();
		int n = bm.Width() * bm.Height(), bpp = bm.BPP();
		if (px && (bpp == 3 || bpp == 4) && n > 0) {
			double sr = 0, sg = 0, sb = 0, sw = 0;
			for (int i = 0; i < n; i += 3) { // every third pixel is plenty
				const uint8_t *p = px + (size_t)i * bpp;
				float r = p[0] / 255.0f, g = p[1] / 255.0f, b = p[2] / 255.0f;
				float mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
				float w = (mx - mn) * mx; // the strongly coloured, bright pixels count
				if (bpp == 4 && p[3] < 128)
					continue;
				sr += r * w; sg += g * w; sb += b * w; sw += w;
			}
			if (sw > 1e-3) { c[0] = (float)(sr / sw); c[1] = (float)(sg / sw); c[2] = (float)(sb / sw); c[3] = 1.0f; }
		}
		it = cache.insert(std::make_pair(&bm, c)).first;
	}
	if (it->second[3] < 0.5f)
		return false;
	out[0] = it->second[0]; out[1] = it->second[1]; out[2] = it->second[2];
	return true;
}

// The player's colour for the outline: as saturated as it goes (the palette's blue is washed out; this makes it blue)
static void xray_colour(float rgba[4]) {
	float mn = rgba[0] < rgba[1] ? rgba[0] : rgba[1], mx;
	if (rgba[2] < mn) mn = rgba[2];
	for (int k = 0; k < 3; k++) rgba[k] -= mn * 0.9f;
	mx = rgba[0] > rgba[1] ? rgba[0] : rgba[1];
	if (rgba[2] > mx) mx = rgba[2];
	if (mx > 0.01f) for (int k = 0; k < 3; k++) rgba[k] /= mx;
}

// ---- Observer outline of a custom ship: a glowing line round its shape, in the player's colour.
// The outline is the ship's silhouette: the edges where a triangle facing the camera meets one facing away (and open edges). Built once
// per model from the mesh, and picked by the camera's side each frame. No textures, so no layering of the ship's own parts to get wrong.
struct xedge { int a, b, t0, t1; }; // the two ends (indices into verts), the triangles either side (t1 = -1: an open edge)
struct xedge_set { std::vector<xedge> e; std::vector<int> tri_v0; };
static std::map<const void *, xedge_set> xray_edge_sets;

static xedge_set& xray_edges_of(render_model& rm) {
	std::map<const void *, xedge_set>::iterator it = xray_edge_sets.find(&rm);
	if (it != xray_edge_sets.end())
		return it->second;
	xedge_set& es = xray_edge_sets[&rm];
	typedef std::tuple<long long, long long, long long, long long, long long, long long> ekey;
	std::map<ekey, int> seen;
	int nb = rm.m.m_textures.m_nBitmaps, ntri = rm.vertcount / 3;
	std::vector<char> use(ntri, 0);
	for (int i = 0; i < nb; i++) {
		const char *bmname = rm.m.m_textures.m_bitmaps[i].Name();
		if (!rm.bmvertcount[i] || (bmname && (strstr(bmname, "thrust2d") || strstr(bmname, "inner") || strstr(bmname, "thrusters"))))
			continue; // the flame disc and the inside of the engines are not part of the outside shape
		for (int t = rm.bmvertofs[i] / 3; t < (rm.bmvertofs[i] + rm.bmvertcount[i]) / 3 && t < ntri; t++)
			use[t] = 1;
	}
	for (int t = 0; t < ntri; t++) {
		if (!use[t])
			continue;
		for (int k = 0; k < 3; k++) {
			int ia = t * 3 + k, ib = t * 3 + (k + 1) % 3;
			const float *pa = rm.verts[ia].pos.v.vec, *pb = rm.verts[ib].pos.v.vec;
			long long qa[3], qb[3];
			for (int c = 0; c < 3; c++) { qa[c] = (long long)floorf(pa[c] * 1000.0f + 0.5f); qb[c] = (long long)floorf(pb[c] * 1000.0f + 0.5f); }
			bool swap = qa[0] != qb[0] ? qa[0] > qb[0] : (qa[1] != qb[1] ? qa[1] > qb[1] : qa[2] > qb[2]);
			ekey key = swap ? ekey(qb[0], qb[1], qb[2], qa[0], qa[1], qa[2]) : ekey(qa[0], qa[1], qa[2], qb[0], qb[1], qb[2]);
			std::map<ekey, int>::iterator f = seen.find(key);
			if (f == seen.end()) {
				xedge ed = { ia, ib, t, -1 };
				seen[key] = (int)es.e.size();
				es.e.push_back(ed);
			} else if (es.e[f->second].t1 < 0)
				es.e[f->second].t1 = t;
		}
	}
	return es;
}

static void xmodel_show_glow_outline(render_model& rm, int mpcolor) {
	(void)mpcolor;
	float rgba[4], unused[4][4];
	int nunused = 0;
	xedge_set& es = xray_edges_of(rm);
	int ntri = rm.vertcount / 3;
	std::vector<signed char> facing(ntri, 0);
	std::vector<float> lines;
	ogl_xray_get(rgba, &nunused, unused);
	xray_colour(rgba);
	// which triangles face the camera (model space): the side of the triangle's plane the camera is on
	for (size_t i = 0; i < es.e.size(); i++) {
		int ts[2] = { es.e[i].t0, es.e[i].t1 };
		for (int q = 0; q < 2; q++) {
			int t = ts[q];
			if (t < 0 || facing[t])
				continue;
			const float *a = rm.verts[t * 3].pos.v.vec, *b = rm.verts[t * 3 + 1].pos.v.vec, *c = rm.verts[t * 3 + 2].pos.v.vec;
			float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
			float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
			facing[t] = (nx * (xray_cam[0] - a[0]) + ny * (xray_cam[1] - a[1]) + nz * (xray_cam[2] - a[2])) > 0 ? 1 : -1;
		}
	}
	for (size_t i = 0; i < es.e.size(); i++) {
		const xedge& ed = es.e[i];
		if (ed.t1 >= 0 && facing[ed.t0] == facing[ed.t1])
			continue; // an edge inside the shape, not on its outline
		const float *pa = rm.verts[ed.a].pos.v.vec, *pb = rm.verts[ed.b].pos.v.vec;
		lines.push_back(pa[0]); lines.push_back(pa[1]); lines.push_back(pa[2]);
		lines.push_back(pb[0]); lines.push_back(pb[1]); lines.push_back(pb[2]);
	}
	if (lines.empty())
		return;
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	OGL_DISABLE(TEXTURE_2D);
	glEnableClientState(GL_VERTEX_ARRAY);
	glDisableClientState(GL_COLOR_ARRAY);
	glVertexPointer(3, GL_FLOAT, 0, &lines[0]);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE); // glows: added to what is behind
	glLineWidth(9.0f);   // the soft glow round it
	glColor4f(rgba[0], rgba[1], rgba[2], 0.10f);
	glDrawArrays(GL_LINES, 0, (GLsizei)(lines.size() / 3));
	glLineWidth(4.0f);
	glColor4f(rgba[0], rgba[1], rgba[2], 0.26f);
	glDrawArrays(GL_LINES, 0, (GLsizei)(lines.size() / 3));
	glLineWidth(1.6f);   // the bright core
	glColor4f(rgba[0] * 0.6f + 0.4f, rgba[1] * 0.6f + 0.4f, rgba[2] * 0.6f + 0.4f, 0.7f);
	glDrawArrays(GL_LINES, 0, (GLsizei)(lines.size() / 3));
	glLineWidth(1.0f);
	glDisableClientState(GL_VERTEX_ARRAY);
}

static void xmodel_show_flat(render_model& rm, int mpcolor, int rim) {
	// The observer outline of a custom ship: the hull in its own texture, brightened to near white (the black windows stay black), and
	// the team-coloured parts in the player's own ship colour. The outline is drawn where a wall hides the ship, so the ship's own
	// depth cannot sort its parts: the triangles are drawn far to near (painter's order, by eye-space depth), so the nearest surface ends
	// up on top and the ship reads as one solid shape.
	int nb = rm.m.m_textures.m_nBitmaps;
	int ntri = rm.vertcount / 3;
	std::vector<int> group(ntri, -1);
	std::vector<std::pair<float, int> > order;
	order.reserve(ntri);
	for (int i = 0; i < nb; i++) {
		const char *bmname = rm.m.m_textures.m_bitmaps[i].Name();
		if (!rm.bmvertcount[i] || (bmname && (strstr(bmname, "thrust2d") || strstr(bmname, "inner") || strstr(bmname, "thrusters"))))
			continue; // the flame disc, and the inside of the engines: not part of the ship's outside
		for (int t = rm.bmvertofs[i] / 3; t < (rm.bmvertofs[i] + rm.bmvertcount[i]) / 3 && t < ntri; t++)
			group[t] = i;
	}
	for (int t = 0; t < ntri; t++) {
		if (group[t] < 0)
			continue;
		float cx = 0, cy = 0, cz = 0;
		for (int k = 0; k < 3; k++) {
			const float *p = rm.verts[t * 3 + k].pos.v.vec;
			cx += p[0]; cy += p[1]; cz += p[2];
		}
		cx /= 3; cy /= 3; cz /= 3;
		order.push_back(std::make_pair(xray_zrow[0] * cx + xray_zrow[1] * cy + xray_zrow[2] * cz + xray_zrow[3], t)); // eye z: the camera looks down -z
	}
	std::sort(order.begin(), order.end(), [](const std::pair<float, int>& a, const std::pair<float, int>& b) { return a.first < b.first; });
	if (order.empty())
		return;

	GLboolean cull_was_on = glIsEnabled(GL_CULL_FACE);
	glDisable(GL_CULL_FACE);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	std::vector<vert> sorted;
	sorted.reserve(order.size() * 3);
	for (size_t q = 0; q < order.size(); q++)
		for (int k = 0; k < 3; k++)
			sorted.push_back(rm.verts[order[q].second * 3 + k]);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	glVertexPointer(3, GL_FLOAT, sizeof(vert), (const void *)&sorted[0].pos);
	glTexCoordPointer(2, GL_FLOAT, sizeof(vert), (const void *)&sorted[0].tex);
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_TEXTURE_COORD_ARRAY);
	glDisableClientState(GL_COLOR_ARRAY);
	if (rim) {
		// The rim: the ship flat in the player's colour, shifted a few pixels in eight directions behind the textured ship. The ship
		// covers the middle, so only a clean outline of its outer shape is left (no inner lines).
		GLint vp[4];
		GLfloat proj[16];
		float rgba[4], unused[4][4];
		int nunused = 0;
		ogl_xray_get(rgba, &nunused, unused);
		{
			// the outline colours, one per ship skin 1-8: blue, red, green, purple, orange, indigo, steel grey, yellow
			static const float skin_rgb[8][3] = {
				{ 0.00f, 0.28f, 0.68f }, { 0.88f, 0.00f, 0.00f }, { 0.00f, 1.00f, 0.00f }, { 0.38f, 0.09f, 0.56f },
				{ 0.69f, 0.38f, 0.09f }, { 0.28f, 0.22f, 0.50f }, { 0.50f, 0.53f, 0.63f }, { 0.72f, 0.69f, 0.19f } };
			if (ogl_xray_skin >= 0 && ogl_xray_skin < 8) {
				for (int k = 0; k < 3; k++) rgba[k] = skin_rgb[ogl_xray_skin][k];
			} else
				xray_colour(rgba);
		}
		glGetIntegerv(GL_VIEWPORT, vp);
		glGetFloatv(GL_PROJECTION_MATRIX, proj);
		OGL_DISABLE(TEXTURE_2D);
		glDisableClientState(GL_TEXTURE_COORD_ARRAY);
		glColor4f(rgba[0], rgba[1], rgba[2], 1.0f);
		glMatrixMode(GL_PROJECTION);
		for (int a = 0; a < 16; a++) {
			float ang = a * 0.392699f, px = 2.0f; // 2 pixels, sixteen directions: solid and smooth
			glPushMatrix();
			glLoadIdentity();
			glTranslatef(cosf(ang) * px * 2.0f / (float)vp[2], sinf(ang) * px * 2.0f / (float)vp[3], 0.0f); // in screen space
			glMultMatrixf(proj);
			glDrawArrays(GL_TRIANGLES, 0, (GLsizei)sorted.size());
			glPopMatrix();
		}
		glMatrixMode(GL_MODELVIEW);
		glEnableClientState(GL_TEXTURE_COORD_ARRAY);
	}
	// the texture is doubled by the combiner (grey metal goes near white); black stays black
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
	glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE);
	glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_TEXTURE);
	glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_PRIMARY_COLOR);
	glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE, 2.2f);
	glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
	glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, GL_PRIMARY_COLOR);
	glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	OGL_ENABLE(TEXTURE_2D);
	int team = mpcolor == -1 ? 0 : mpcolor >= 7 ? 1 : mpcolor + 2; // as the normal ship picks its colour
	size_t n = 0;
	while (n < order.size()) {
		int g = group[order[n].second];
		size_t first = n;
		for (; n < order.size() && group[order[n].second] == g; n++)
			;
		if (rm.m.m_textures.m_bitmaps[g].Team() && team && rm.m.m_textures.m_bitmaps[g].Team() != team) {
			for (int j = 0; j < nb; j++)
				if (rm.m.m_textures.m_bitmaps[j].Team() == team)
					glBindTexture(GL_TEXTURE_2D, rm.bmtex[j]);
		} else
			glBindTexture(GL_TEXTURE_2D, rm.bmtex[g]);
		glDrawArrays(GL_TRIANGLES, (GLint)(first * 3), (GLsizei)((n - first) * 3));
	}
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE, 1.0f);
	glDisableClientState(GL_VERTEX_ARRAY);
	glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	OGL_DISABLE(TEXTURE_2D);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	if (cull_was_on)
		glEnable(GL_CULL_FACE);
}

void xmodel_show(void *model, int mpcolor, g3s_lrgb *light) {
	render_model& rm = *(render_model *)model;
	if (ogl_xray_flat) {
		if (ogl_xray_style) {
			xmodel_show_glow_outline(rm, mpcolor); // Ctrl+O, second look: a soft glowing line round the shape, behind...
			xmodel_show_flat(rm, mpcolor, 0);      // ...the solid ship
		} else
			xmodel_show_flat(rm, mpcolor, 1);      // first look: the solid ship with a clean rim
		return;
	}
	int num_bitmaps = rm.m.m_textures.m_nBitmaps;

	if (GameCfg.ClassicDepth && !(Game_mode & GM_MULTI))
		glEnable(GL_DEPTH_TEST);

	float color_alpha;
	if (tmap_drawer_ptr == draw_tmap_flat) { // cloaked effect
		OGL_DISABLE(TEXTURE_2D);
		color_alpha = 1.0 - (grd_curcanv->cv_fade_level/(GLfloat)GR_FADE_LEVELS) * 0.9;
		glColor4f(0, 0, 0, color_alpha);
	} else {
		OGL_ENABLE(TEXTURE_2D);
		color_alpha = (grd_curcanv->cv_fade_level >= GR_FADE_OFF)?1.0:(1.0 - (float)grd_curcanv->cv_fade_level / ((float)GR_FADE_LEVELS - 1.0));
		glColor4f(f2fl(light->r), f2fl(light->g), f2fl(light->b), color_alpha);
	}

	glBindBuffer(GL_ARRAY_BUFFER, rm.vbo);
	glVertexPointer(3, GL_FLOAT, sizeof(vert), (void *)0);
	glTexCoordPointer(2, GL_FLOAT, sizeof(vert), (void *)offsetof(vert, tex));
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_TEXTURE_COORD_ARRAY);
	int team = mpcolor == -1 ? 0 : mpcolor >= 7 ? 1 : mpcolor + 2;
	// robots: per-pixel dynamic light; lasers: glow (ogl_fx)
	GLuint fx_prog = tmap_drawer_ptr == draw_tmap ? ogl_fx_lit_program() : 0;
	GLint fx_prev_prog = 0;
	if (fx_prog) {
		glGetIntegerv(GL_CURRENT_PROGRAM, &fx_prev_prog);
		glUseProgram(fx_prog);
		ogl_fx_face_attrib(ogl_fx_face_lit);
	}
	for (int i = 0; i < num_bitmaps; i++) {
		if (!rm.bmvertcount[i])
			continue;
		if (rm.m.m_textures.m_bitmaps[i].Team() && team && rm.m.m_textures.m_bitmaps[i].Team() != team) {
			for (int j = 0; j < num_bitmaps; j++)
				if (rm.m.m_textures.m_bitmaps[j].Team() == team)
					glBindTexture(GL_TEXTURE_2D, rm.bmtex[j]);
		} else
			glBindTexture(GL_TEXTURE_2D, rm.bmtex[i]);
		// the engine flame disc (thrust2d): cut by the hull like any solid, but it writes no depth, so the glow behind it
		// and the fans through it still show
		const char *bmname = rm.m.m_textures.m_bitmaps[i].Name();
		bool flame = bmname && strstr(bmname, "thrust2d");
		if (flame && ogl_xray_redrawing)
			continue; // the observer outline pass: this texture is fully transparent, the flame ball shows through
		GLboolean depth_was_on = GL_FALSE;
		if (flame) {
			depth_was_on = glIsEnabled(GL_DEPTH_TEST);
			glEnable(GL_DEPTH_TEST);
			glDepthMask(GL_FALSE);
		}
		glDrawArrays(GL_TRIANGLES, rm.bmvertofs[i], rm.bmvertcount[i]);
		if (flame) {
			glDepthMask(GL_TRUE);
			if (!depth_was_on)
				glDisable(GL_DEPTH_TEST);
		}
	}
	if (fx_prog) {
		ogl_fx_face_attrib(-1);
		glUseProgram((GLuint)fx_prev_prog);
	}
	glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	glDisableClientState(GL_VERTEX_ARRAY);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	if (GameCfg.ClassicDepth && !(Game_mode & GM_MULTI))
		glDisable(GL_DEPTH_TEST);
}

#if 0
#define GLAPIENTRY
#define GL_DEBUG_TYPE_ERROR               0x824C
#define GL_DEBUG_OUTPUT                   0x92E0

void GLAPIENTRY gl_debug_callback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length,
	const GLchar* message, const void* userParam) {
	//if (severity == 0x826b) return;
	fprintf(stderr, "GL CALLBACK: %s type = 0x%x, severity = 0x%x, message = %s\n",
		(type == GL_DEBUG_TYPE_ERROR ? "** GL ERROR **" : ""),
		type, severity, message);
}

void gl_debug() {
	glEnable(GL_DEBUG_OUTPUT);
	glDebugMessageCallback(gl_debug_callback, 0 );
	glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DEBUG_SEVERITY_NOTIFICATION, 0, NULL, GL_FALSE);
}
#endif

void xmodel_show_at(void *model, vms_vector *pos, vms_matrix *orient, int mpcolor, g3s_lrgb *light) {
	if (!((render_model *)model)->glloaded)
		xmodel_load_gl(model);

	vms_vector v,v2,vpos;
	vms_matrix vmat,m;
	vm_vec_sub(&v,&View_position,pos);
	vm_vec_rotate(&v2,&v,orient);
	vm_copy_transpose_matrix(&m,orient);
	vm_matrix_x_matrix(&vmat,&m,&View_matrix);
	vm_vec_rotate(&vpos,&v2,&vmat);

	vpos.z *= -1;

	// create 4x4 lookat matrix
	float fm[16];
	fix vmat_elem[] = { vmat.rvec.x, vmat.rvec.y, vmat.rvec.z,
		vmat.uvec.x, vmat.uvec.y, vmat.uvec.z,
		vmat.fvec.x, vmat.fvec.y, vmat.fvec.z };
	for (int i = 0; i < 3; i++) {
		for (int j = 0; j < 3; j++)
			fm[i * 4 + j] = f2fl(vmat_elem[j * 3 + i]);
		fm[i * 4 + 3] = 0;
	}
	fix vpos_elem[] = { vpos.x, vpos.y, vpos.z };
	for (int j = 0; j < 3; j++)
		fm[3 * 4 + j] = -f2fl(vpos_elem[j]);
	fm[15] = 1;

	// forward vec -> backward vec
	for (int j = 0; j < 3; j++)
		fm[2 + j * 4] *= -1;

	xray_zrow[0] = fm[2]; xray_zrow[1] = fm[6]; xray_zrow[2] = fm[10]; xray_zrow[3] = fm[14];
	glPushMatrix();
	glLoadMatrixf(fm);
	if (ogl_xray_flat) {
		xray_cam[0] = f2fl(v2.x); xray_cam[1] = f2fl(v2.y); xray_cam[2] = f2fl(v2.z);
		float rgba[4], wh[4][4];
		int nh = 0;
		ogl_xray_get(rgba, &nh, wh);
		for (int h = 0; h < nh; h++) {
			vms_vector wd, md;
			wd.x = fl2f(wh[h][0]); wd.y = fl2f(wh[h][1]); wd.z = fl2f(wh[h][2]);
			vm_vec_rotate(&md, &wd, orient);
			wh[h][0] = f2fl(md.x); wh[h][1] = f2fl(md.y); wh[h][2] = f2fl(md.z);
		}
		xray_nmhit = nh; for (int h = 0; h < nh; h++) for (int c = 0; c < 4; c++) xray_mhit[h][c] = wh[h][c];
	}
	xmodel_show(model, mpcolor, light);
	glPopMatrix();
}

void xmodel_free_all() {
	for (int i = 0; i < NUM_XMODELS; i++)
		if (xmodels[i]) {
			xmodel_free(xmodels[i]);
			xmodels[i] = NULL;
		}
}

void xmodel_load_all() {
	static int free_registered;
	for (int i = 0; i < NUM_XMODELS; i++)
		if (!xmodels[i])
			xmodels[i] = xmodel_load(xmodelnames[i]);
	if (!free_registered) {
		atexit(xmodel_free_all);
		free_registered = 1;
	}
}

void xmodel_load_gl_all() {
	for (int i = 0; i < NUM_XMODELS; i++)
		if (xmodels[i])
			xmodel_load_gl(xmodels[i]);
}

void xmodel_free_gl_all() {
	for (int i = 0; i < NUM_XMODELS; i++)
		if (xmodels[i])
			xmodel_free_gl(xmodels[i]);
}

static int xmodel_xlate(enum xmodel_type mt, int modelnum) {
	if (mt == XM_POLYOBJ && modelnum >= 0 && modelnum < SDL_arraysize(xmodel_polyobj_xlate))
		return xmodel_polyobj_xlate[modelnum];
	if (mt == XM_POWERUP && modelnum == POW_VULCAN_WEAPON && gauss_mode() && xmodels[model_pow_gauss])
		return model_pow_gauss; // "Vulcan becomes Gauss" (falls back to vulcan.ase without gauss.ase)
	if (mt == XM_POWERUP && modelnum >= 0 && modelnum < SDL_arraysize(xmodel_powerup_xlate))
		return xmodel_powerup_xlate[modelnum];
	if (mt == XM_WEAPON && modelnum == PROXIMITY_ID)
		return model_weapon_proxmine;
	return -1;
}

// returns 1 if drawn
int xmodel_show_if_loaded(enum xmodel_type mt, int modelnum, vms_vector *pos, vms_matrix *orient, int mpcolor, g3s_lrgb *light) {
	int xmodelnum = xmodel_xlate(mt, modelnum);
	if (xmodelnum == -1 || !xmodels[xmodelnum])
		return 0;
	xmodel_show_at(xmodels[xmodelnum], pos, orient, xmodelnum == model_pyrogl ? mpcolor : -1, light);
	return 1;
}

int xmodel_exists(enum xmodel_type mt, int modelnum) {
	int xmodelnum = xmodel_xlate(mt, modelnum);
	return xmodelnum != -1 && xmodels[xmodelnum];
}

// The two thrusters of a ship mesh, taken from the mesh itself: the middle of the vertices in the rear tenth of its
// length, on each side of the centre line. out[0] is on +x, out[1] on -x: x, y, z (the very back edge) and the radius
// of the opening (the mean distance of the last 3 percent of the length from that middle; 0 if it cannot be told), in
// model units. Returns 0 when this ship has no mesh or the rear does not split into two sides.
int xmodel_engine_points(int modelnum, float out[2][4]) {
	int xmodelnum = xmodel_xlate(XM_POLYOBJ, modelnum);
	if (xmodelnum == -1 || !xmodels[xmodelnum])
		return 0;
	render_model& rm = *(render_model *)xmodels[xmodelnum];
	float minz = 1e30f, maxz = -1e30f;
	for (int i = 0; i < rm.vertcount; i++) {
		float z = rm.verts[i].pos.v.coord.z;
		if (z < minz) minz = z;
		if (z > maxz) maxz = z;
	}
	if (rm.vertcount <= 0)
		return 0;
	float edge = minz + (maxz - minz) * 0.1f, rim = minz + (maxz - minz) * 0.03f, sum[2][2] = { { 0, 0 }, { 0, 0 } };
	int n[2] = { 0, 0 };
	for (int i = 0; i < rm.vertcount; i++) {
		const float *p = rm.verts[i].pos.v.vec;
		int side = p[0] < 0;
		if (p[2] > edge || p[0] == 0)
			continue;
		sum[side][0] += p[0]; sum[side][1] += p[1]; n[side]++;
	}
	if (!n[0] || !n[1])
		return 0;
	for (int s = 0; s < 2; s++) {
		out[s][0] = sum[s][0] / n[s];
		out[s][1] = sum[s][1] / n[s];
		out[s][2] = minz;
		float dsum = 0;
		int dn = 0;
		for (int i = 0; i < rm.vertcount; i++) {
			const float *p = rm.verts[i].pos.v.vec;
			if (p[2] > rim || p[0] == 0 || (p[0] < 0) != s)
				continue;
			dsum += sqrtf((p[0] - out[s][0]) * (p[0] - out[s][0]) + (p[1] - out[s][1]) * (p[1] - out[s][1]));
			dn++;
		}
		out[s][3] = dn >= 3 ? dsum / dn : 0;
	}
	return 1;
}

// The fan disc of each thruster: the flame face "thrust2d" of a ship mesh (the new pyro has one inside each tube). out[0] is on
// +x, out[1] on -x: x, y, z of the middle of the face and its radius, in model units. Returns 0 when the ship has no such face.
int xmodel_fan_points(int modelnum, float out[2][4]) {
	int xmodelnum = xmodel_xlate(XM_POLYOBJ, modelnum);
	if (xmodelnum == -1 || !xmodels[xmodelnum])
		return 0;
	render_model& rm = *(render_model *)xmodels[xmodelnum];
	int nb = rm.m.m_textures.m_nBitmaps, found = -1;
	for (int i = 0; i < nb; i++) {
		const char *nm = rm.m.m_textures.m_bitmaps[i].Name();
		if (nm && strstr(nm, "thrust2d") && rm.bmvertcount[i])
			found = i;
	}
	if (found < 0)
		return 0;
	float sum[2][3] = { { 0, 0, 0 }, { 0, 0, 0 } };
	int n[2] = { 0, 0 };
	for (int v = rm.bmvertofs[found]; v < rm.bmvertofs[found] + rm.bmvertcount[found]; v++) {
		const float *p = rm.verts[v].pos.v.vec;
		int side = p[0] < 0;
		sum[side][0] += p[0]; sum[side][1] += p[1]; sum[side][2] += p[2]; n[side]++;
	}
	if (!n[0] || !n[1])
		return 0;
	for (int s = 0; s < 2; s++) {
		float rmax = 0;
		out[s][0] = sum[s][0] / n[s]; out[s][1] = sum[s][1] / n[s]; out[s][2] = sum[s][2] / n[s];
		for (int v = rm.bmvertofs[found]; v < rm.bmvertofs[found] + rm.bmvertcount[found]; v++) {
			const float *p = rm.verts[v].pos.v.vec;
			if ((p[0] < 0) != s)
				continue;
			float d = sqrtf((p[0] - out[s][0]) * (p[0] - out[s][0]) + (p[1] - out[s][1]) * (p[1] - out[s][1]));
			if (d > rmax) rmax = d;
		}
		out[s][3] = rmax;
	}
	return 1;
}

// Does a shot (a ray from `from` along the unit vector `dir`, up to `len`) reach the ship's hull: the custom model's own triangles?
// 1: yes, *out is where it hits the hull; 0: it passes the hull (it only touched the collision sphere / the bubble); -1: no custom model to test.
int xmodel_ship_ray(int modelnum, vms_vector *pos, vms_matrix *orient, vms_vector *from, vms_vector *dir, fix len, vms_vector *out) {
	int xmodelnum = xmodel_xlate(XM_POLYOBJ, modelnum);
	if (xmodelnum == -1 || !xmodels[xmodelnum])
		return -1;
	render_model& rm = *(render_model *)xmodels[xmodelnum];
	vms_vector v, o, d;
	vm_vec_sub(&v, from, pos);
	vm_vec_rotate(&o, &v, orient);   // into the model's own space
	vm_vec_rotate(&d, dir, orient);
	const float ox = f2fl(o.x), oy = f2fl(o.y), oz = f2fl(o.z), dx = f2fl(d.x), dy = f2fl(d.y), dz = f2fl(d.z), maxt = f2fl(len);
	int nb = rm.m.m_textures.m_nBitmaps, ntri = rm.vertcount / 3;
	std::vector<char> use(ntri, 0);
	for (int i = 0; i < nb; i++) {
		const char *bmname = rm.m.m_textures.m_bitmaps[i].Name();
		if (!rm.bmvertcount[i] || (bmname && (strstr(bmname, "thrust2d") || strstr(bmname, "inner") || strstr(bmname, "thrusters"))))
			continue;
		for (int t = rm.bmvertofs[i] / 3; t < (rm.bmvertofs[i] + rm.bmvertcount[i]) / 3 && t < ntri; t++)
			use[t] = 1;
	}
	float best = 1e30f;
	for (int t = 0; t < ntri; t++) {
		if (!use[t])
			continue;
		const float *a = rm.verts[t * 3].pos.v.vec, *b = rm.verts[t * 3 + 1].pos.v.vec, *c = rm.verts[t * 3 + 2].pos.v.vec;
		float e1x = b[0] - a[0], e1y = b[1] - a[1], e1z = b[2] - a[2], e2x = c[0] - a[0], e2y = c[1] - a[1], e2z = c[2] - a[2];
		float px = dy * e2z - dz * e2y, py = dz * e2x - dx * e2z, pz = dx * e2y - dy * e2x;
		float det = e1x * px + e1y * py + e1z * pz;
		if (det > -1e-9f && det < 1e-9f)
			continue;
		float inv = 1.0f / det, tx = ox - a[0], ty = oy - a[1], tz = oz - a[2];
		float u = (tx * px + ty * py + tz * pz) * inv;
		if (u < 0.0f || u > 1.0f)
			continue;
		float qx = ty * e1z - tz * e1y, qy = tz * e1x - tx * e1z, qz = tx * e1y - ty * e1x;
		float w = (dx * qx + dy * qy + dz * qz) * inv;
		if (w < 0.0f || u + w > 1.0f)
			continue;
		float dist = (e2x * qx + e2y * qy + e2z * qz) * inv;
		if (dist >= 0.0f && dist < best)
			best = dist;
	}
	if (best > maxt)
		return 0;
	vm_vec_scale_add(out, from, dir, fl2f(best));
	return 1;
}
