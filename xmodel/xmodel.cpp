#include <stdio.h>
#include <stddef.h>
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

void xmodel_show(void *model, int mpcolor, g3s_lrgb *light) {
	render_model& rm = *(render_model *)model;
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

	glPushMatrix();
	glLoadMatrixf(fm);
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
