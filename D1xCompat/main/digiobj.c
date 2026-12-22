/*
THE COMPUTER CODE CONTAINED HEREIN IS THE SOLE PROPERTY OF PARALLAX
SOFTWARE CORPORATION ("PARALLAX").  PARALLAX, IN DISTRIBUTING THE CODE TO
END-USERS, AND SUBJECT TO ALL OF THE TERMS AND CONDITIONS HEREIN, GRANTS A
ROYALTY-FREE, PERPETUAL LICENSE TO SUCH END-USERS FOR USE BY SUCH END-USERS
IN USING, DISPLAYING,  AND CREATING DERIVATIVE WORKS THEREOF, SO LONG AS
SUCH USE, DISPLAY OR CREATION IS FOR NON-COMMERCIAL, ROYALTY OR REVENUE
FREE PURPOSES.  IN NO EVENT SHALL THE END-USER USE THE COMPUTER CODE
CONTAINED HEREIN FOR REVENUE-BEARING PURPOSES.  THE END-USER UNDERSTANDS
AND AGREES TO THE TERMS HEREIN AND ACCEPTS THE SAME BY USE OF THIS FILE.
COPYRIGHT 1993-1999 PARALLAX SOFTWARE CORPORATION.  ALL RIGHTS RESERVED.
*/


#include <stdlib.h>
#include <stdio.h>
#include <fcntl.h>

#include <string.h>
#include <ctype.h>

#include "fix.h"
#include "object.h"
#include "timer.h"
#include <math.h>
#include "joy.h"
#include "digi.h"
#include "sounds.h"
#include "args.h"
#include "console.h"
#include "key.h"
#include "newdemo.h"
#include "game.h"
#include "dxxerror.h"
#include "wall.h"
#include "piggy.h"
#include "text.h"
#include "kconfig.h"
#include "config.h"
#include "vclip.h"
#include "powerup.h"
#include "laser.h"
#include "fvi.h"

#define SOF_USED				1 		// Set if this sample is used
#define SOF_PLAYING			2		// Set if this sample is playing on a channel
#define SOF_LINK_TO_OBJ		4		// Sound is linked to a moving object. If object dies, then finishes play and quits.
#define SOF_LINK_TO_POS		8		// Sound is linked to segment, pos
#define SOF_PLAY_FOREVER	16		// Play forever (or until level is stopped), otherwise plays once
#define SOF_PERMANENT		32		// Part of the level, like a waterfall or fan

typedef struct sound_object {
	short			signature;		// A unique signature to this sound
	ubyte			flags;			// Used to tell if this slot is used and/or currently playing, and how long.
	ubyte			pad;				//	Keep alignment
	fix			max_volume;		// Max volume that this sound is playing at
	fix			max_distance;	// The max distance that this sound can be heard at...
	int			volume;			// Volume that this sound is playing at
	int			pan;				// Pan value that this sound is playing at
	int			channel;			// What channel this is playing on, -1 if not playing
	short			soundnum;		// The sound number that is playing
	int			loop_start;		// The start point of the loop. -1 means no loop
	int			loop_end;		// The end point of the loop
	union {
		struct {
			short			segnum;				// Used if SOF_LINK_TO_POS field is used
			short			sidenum;
			vms_vector	position;
		} pos;
		struct {
			short			objnum;				// Used if SOF_LINK_TO_OBJ field is used
			short			objsignature;
		} obj;
	} link_type;
} sound_object;

#define MAX_SOUND_OBJECTS 150
sound_object SoundObjects[MAX_SOUND_OBJECTS];
short next_signature=0;

int N_active_sound_objects=0;

int digi_sounds_initialized=0;

/* Find the sound which actually equates to a sound number */
int digi_xlat_sound(int soundno)
{
	if (soundno < 0)
		return -1;

	if (GameArg.SysLowMem)
	{
		soundno = AltSounds[soundno];
		if (soundno == 255)
			return -1;
	}

	//Assert(Sounds[soundno] != 255);	//if hit this, probably using undefined sound
	if (Sounds[soundno] == 255)
		return -1;

	return Sounds[soundno];
}

int digi_unxlat_sound(int soundno)
{
	int i;
	ubyte *table = (GameArg.SysLowMem?AltSounds:Sounds);

	if ( soundno < 0 ) return -1;

	for (i=0;i<MAX_SOUNDS;i++)
		if (table[i] == soundno)
			return i;

	Int3();
	return 0;
}


// original Descent sound: while a demo plays, or with the "D2 Sound Occlusion" box off
int digi_stock_sound(void) { return Newdemo_state == ND_STATE_PLAYBACK || !GameCfg.HDSounds; }

static int Loc_stock = 0;	// set while a sound that must stay exactly as the game has it gets its volume and pan (sound-test build)

void digi_get_sound_loc( vms_matrix * listener, vms_vector * listener_pos, int listener_seg, vms_vector * sound_pos, int sound_seg, fix max_volume, int *volume, int *pan, fix max_distance )
{

	vms_vector	vector_to_sound;
	fix angle_from_ear, cosang,sinang;
	fix distance;
	fix path_distance;

	*volume = 0;
	*pan = 0;

	max_distance = (max_distance*5)/4;		// Make all sounds travel 1.25 times as far.

	//	Warning: Made the vm_vec_normalized_dir be vm_vec_normalized_dir_quick and got illegal values to acos in the fang computation.
	distance = vm_vec_normalized_dir_quick( &vector_to_sound, sound_pos, listener_pos );

	if (distance < max_distance )	{
		int num_search_segs = f2i(max_distance/20);
		if ( num_search_segs < 1 ) num_search_segs = 1;

		if (is_observer())
			path_distance = vm_vec_dist(listener_pos, sound_pos);
		else if (GameCfg.HDSounds) { // D2 Sound Occlusion: closed doors and walls block the sound
			path_distance = find_connected_distance_sound(listener_pos, listener_seg, sound_pos, sound_seg, num_search_segs, WID_RENDPAST_FLAG+WID_FLY_FLAG );
#ifdef DXX_MOVING_SOUND
			// Test build: a blocked path is muffled. Heard this many dB under the open way, by straight distance in cubes
			// (RETHINK's table): 0.5 per cube up to 2, then 1 per cube (4 cubes 3 dB, 10 cubes 9 dB), then fading evenly to silent at 14.
			if ( digi_stock_sound() )
				;	// demos sound like normal Descent
			else if ( path_distance < 0 ) {
				float cubes = f2fl( distance ) / 20.0f;
				if ( cubes < 14.0f ) {
					float db = cubes < 2.0f ? cubes * 0.5f : cubes <= 10.0f ? cubes - 1.0f : 9.0f;
					fix v;
					if ( !Loc_stock )
						db /= 1.4f;	// the distance curve (-soundcurve 14) stretches the cut by this much again
					v = (fix)( (float)( max_volume - fixdiv( distance, max_distance ) ) * powf( 10.0f, -db / 20.0f ) * ( cubes > 10.0f ? ( 14.0f - cubes ) / 4.0f : 1.0f ) );
					if ( v > 0 )
						path_distance = fixmul( max_volume - v, max_distance );
				}
			}
			// An open way to the sound is measured in a straight line. The game measures it from cube to cube, and that figure
			// jumps (about 10 dB at a door) the moment the ship steps over a cube boundary. A blocked one keeps its blocking.
			else if ( !Loc_stock && !digi_stock_sound() && path_distance > -1 )
				path_distance = distance;
#endif
		}
		else {
			path_distance = find_connected_distance(listener_pos, listener_seg, sound_pos, sound_seg, num_search_segs, WID_RENDPAST_FLAG+WID_FLY_FLAG );
#ifdef DXX_MOVING_SOUND
			if ( !Loc_stock && path_distance > -1 && !digi_stock_sound() )
				path_distance = distance;	// straight line, as above
#endif
		}
#ifdef DXX_MOVING_SOUND
		// What can be seen is not blocked: the cube-to-cube search calls a sound just past a cube's edge blocked or far.
		// A clear straight line (ending just short of the sound, which often lies on a wall) makes it open.
		if ( !is_observer() && !digi_stock_sound() && (path_distance < 0 || Loc_stock) ) {
			fvi_query fq;
			fvi_info hit;
			vms_vector end;
			vm_vec_scale_add( &end, listener_pos, &vector_to_sound, distance > F1_0*3 ? distance - F1_0*2 : distance );
			memset( &fq, 0, sizeof(fq) );
			fq.p0 = listener_pos;
			fq.p1 = &end;
			fq.startseg = listener_seg;
			fq.rad = 0;
			fq.thisobjnum = -1;
			fq.ignore_obj_list = NULL;
			fq.flags = FQ_TRANSWALL;
			if ( find_vector_intersection( &fq, &hit ) == HIT_NONE )
				path_distance = distance;
		}
#endif
		
		if ( path_distance > -1 )	{
			*volume = max_volume - fixdiv(path_distance,max_distance);
			if (*volume > 0 )	{
				angle_from_ear = vm_vec_delta_ang_norm(&listener->rvec,&vector_to_sound,&listener->uvec);
				fix_sincos(angle_from_ear,&sinang,&cosang);
				if (GameCfg.ReverseStereo) cosang *= -1;
				*pan = (cosang + F1_0)/2;
			} else {
				*volume = 0;
			}
		}
	}

#ifdef DXX_MOVING_SOUND
	if ( !digi_stock_sound() )
	{	// every sound placed in the world is -worldcut dB down (default 4), so your own ship's sounds, played flat, hold up against them
		static float world_gain = -1.0f;
		extern int get_int_arg(char *arg_name, int default_value);
		if ( world_gain < 0.0f ) {
			int c = get_int_arg( "-worldcut", 0 );
			world_gain = powf( 10.0f, -(float)( c < 0 ? 0 : c > 18 ? 18 : c ) / 20.0f );
		}
		*volume = (int)( (float)*volume * world_gain );
		// -frontboost N dB more for sounds ahead, fading to none at the sides; never past full, where the mixer jumps to its top level
		static int front = -1;
		if ( front < 0 ) {
			front = get_int_arg( "-frontboost", 1 );
			front = front < 0 ? 0 : front > 6 ? 6 : front;
		}
		fix ahead = vm_vec_dot( &listener->fvec, &vector_to_sound );
		if ( front && ahead > 0 && *volume > 0 && *volume < F1_0 ) {
			*volume = (int)( (float)*volume * powf( 10.0f, (float)front * ( (float)ahead / (float)F1_0 ) / 20.0f ) );
			if ( *volume > F1_0 ) *volume = F1_0;
		}
	}
#endif
}

void digi_play_sample_once( int soundno, fix max_volume )
{
	if ( Newdemo_state == ND_STATE_RECORDING )
		newdemo_record_sound( soundno );

	soundno = digi_xlat_sound(soundno);

	if (soundno < 0 ) return;

   // start the sample playing
	digi_start_sound( soundno, max_volume, 0xffff/2, 0, -1, -1, -1 );
}


void digi_play_sample( int soundno, fix max_volume )
{
	if ( Newdemo_state == ND_STATE_RECORDING )
		newdemo_record_sound( soundno );

	soundno = digi_xlat_sound(soundno);

	if (soundno < 0 ) return;

   // start the sample playing
	digi_start_sound( soundno, max_volume, 0xffff/2, 0, -1, -1, -1 );
}


// The cockpit sound of an event at the player's own ship (your gunfire): flat while playing, as always. A dem2 records
// it by place instead of flat, so watching another player does not play it from the recorder's cockpit.
// -demolog: a flushed line before and after each step, so a game that dies here leaves the last step in the gamelog
#define DIGI_CRUMB(...) do { if ( GameArg.DemoLog ) { con_printf( CON_NORMAL, __VA_ARGS__ ); con_flush_log(); } } while (0)
// a segment a sound can be placed in; anything else (dead, between levels) plays flat
static int digi_seg_ok( int segnum ) { return segnum >= 0 && segnum <= Highest_segment_index; }

void digi_play_sample_at( int soundno, fix max_volume, short segnum, vms_vector *pos )
{
	DIGI_CRUMB( "sound-at: sound %d seg %d recording %d\n", soundno, (int)segnum, Newdemo_state == ND_STATE_RECORDING );
	if ( Newdemo_state == ND_STATE_RECORDING && !(digi_seg_ok( segnum ) && pos && newdemo_record_sound_at( soundno, segnum, pos, max_volume, F1_0 * 256 )) )
		newdemo_record_sound( soundno );
	DIGI_CRUMB( "sound-at: recorded\n" );

	soundno = digi_xlat_sound(soundno);

	if (soundno < 0 ) return;

	digi_start_sound( soundno, max_volume, 0xffff/2, 0, -1, -1, -1 );
	DIGI_CRUMB( "sound-at: played\n" );
}

void digi_play_sample_ship( int soundno, fix max_volume )
{
	DIGI_CRUMB( "sound-ship: sound %d console object %s\n", soundno, ConsoleObject ? "set" : "NULL" );
	if ( ConsoleObject && digi_seg_ok( ConsoleObject->segnum ) )
		digi_play_sample_at( soundno, max_volume, ConsoleObject->segnum, &ConsoleObject->pos );
	else
		digi_play_sample( soundno, max_volume );
}

// Set by other files around a sound call so the sound-test build knows which sounds follow the ship's turns
int Digi_follow_weapon = -1;	// the weapon id whose blast or wall hit is making the sound (collide.c, fireball.c)
int Digi_follow_pickup = 0;	// another player's pickup sound (multi.c)
int Digi_laser_hit = 0;	// a ship's inner laser bolt hitting a wall (collide.c): both bolts sound, 6 dB down each, and follow the turns
int Digi_no_jump = 0;	// keep this sound at or under full volume: over it the mixer jumps to its top level (laser.c)
int Digi_follow_door = 0;	// a door opening or closing (wall.c)
int Digi_follow_pan = 0;	// pan only follows, volume as made: robot damage, enemy fire, others' smart missile (collide.c, laser.c)

// true if sound_num is the sound some powerup makes when it is picked up
int digi_is_pickup_sound( int sound_num )
{
	int i;
	for ( i = 0; i < N_powerup_types; i++ )
		if ( Powerup_info[i].hit_sound == sound_num )
			return 1;
	return 0;
}

int Digi_force_directional = 0;	// see fireball.c and the moving sounds below
static int Digi_sound_at_recorded; // set while digi_play_sound_at has recorded the sound by place

static int digi_play_sample_3d_ch( int soundno, int angle, int volume, int no_dups );

void digi_play_sample_3d( int soundno, int angle, int volume, int no_dups )
{
	digi_play_sample_3d_ch( soundno, angle, volume, no_dups );
}

static int digi_play_sample_3d_ch( int soundno, int angle, int volume, int no_dups )
{

	no_dups = 1;

	if ( Newdemo_state == ND_STATE_RECORDING && !Digi_sound_at_recorded )		{
		if ( no_dups )
			newdemo_record_sound_3d_once( soundno, angle, volume );
		else
			newdemo_record_sound_3d( soundno, angle, volume );
	}

	soundno = digi_xlat_sound(soundno);

	if (soundno < 0 ) return -1;

	if (volume < 10 ) return -1;

   // start the sample playing
	return digi_start_sound( soundno, volume, angle, 0, -1, -1, -1 );
}


void SoundQ_init();
void SoundQ_process();
void SoundQ_pause();

void digi_init_sounds()
{
	int i;

	SoundQ_init();

	digi_stop_all_channels();

	digi_stop_looping_sound();
	for (i=0; i<MAX_SOUND_OBJECTS; i++ )	{
		SoundObjects[i].channel = -1;
		SoundObjects[i].flags = 0;	// Mark as dead, so some other sound can use this sound
	}
	N_active_sound_objects = 0;
	digi_sounds_initialized = 1;
}

extern int digi_max_channels;

// plays a sample that loops forever.
// Call digi_stop_channe(channel) to stop it.
// Call digi_set_channel_volume(channel, volume) to change volume.
// if loop_start is -1, entire sample loops
// Returns the channel that sound is playing on, or -1 if can't play.
// This could happen because of no sound drivers loaded or not enough channels.
int digi_looping_sound = -1;
int digi_looping_volume = 0;
int digi_looping_start = -1;
int digi_looping_end = -1;
int digi_looping_channel = -1;

void digi_play_sample_looping_sub()
{
	if ( digi_looping_sound > -1 )
		digi_looping_channel  = digi_start_sound( digi_looping_sound, digi_looping_volume, 0xFFFF/2, 1, digi_looping_start, digi_looping_end, -1 );
}

void digi_play_sample_looping( int soundno, fix max_volume,int loop_start, int loop_end )
{
	soundno = digi_xlat_sound(soundno);

	if (soundno < 0 ) return;

	if (digi_looping_channel>-1)
		digi_stop_sound( digi_looping_channel );

	digi_looping_sound = soundno;
	digi_looping_volume = max_volume;
	digi_looping_start = loop_start;
	digi_looping_end = loop_end;
	digi_play_sample_looping_sub();
}

void digi_change_looping_volume( fix volume )
{
	if ( digi_looping_channel > -1 )
		digi_set_channel_volume( digi_looping_channel, volume );
	digi_looping_volume = volume;
}

void digi_stop_looping_sound()
{
	if ( digi_looping_channel > -1 )
		digi_stop_sound( digi_looping_channel );
	digi_looping_channel = -1;
	digi_looping_sound = -1;
}

void digi_pause_looping_sound()
{
	if ( digi_looping_channel > -1 )
		digi_stop_sound( digi_looping_channel );
	digi_looping_channel = -1;
}

void digi_unpause_looping_sound()
{
	digi_play_sample_looping_sub();
}

//hack to not start object when loading level
int Dont_start_sound_objects = 0;

void digi_start_sound_object(int i)
{
	// start sample structures
	SoundObjects[i].channel =  -1;

	if ( SoundObjects[i].volume <= 0 )
		return;

	if ( Dont_start_sound_objects )
		return;

// -- MK, 2/22/96 -- 	if ( Newdemo_state == ND_STATE_RECORDING )
// -- MK, 2/22/96 -- 		newdemo_record_sound_3d_once( digi_unxlat_sound(SoundObjects[i].soundnum), SoundObjects[i].pan, SoundObjects[i].volume );

	// only use up to half the sound channels for "permanent" sounts
	if ((SoundObjects[i].flags & SOF_PERMANENT) && (N_active_sound_objects >= max(1, digi_max_channels / 4)))
		return;

	// start the sample playing

	SoundObjects[i].channel = digi_start_sound( SoundObjects[i].soundnum,
										SoundObjects[i].volume,
										SoundObjects[i].pan,
										SoundObjects[i].flags & SOF_PLAY_FOREVER,
										SoundObjects[i].loop_start,
										SoundObjects[i].loop_end, i );

	if (SoundObjects[i].channel > -1 )
		N_active_sound_objects++;
}

//sounds longer than this get their 3d aspects updated
#define SOUND_3D_THRESHHOLD  (digi_sample_rate * 3 / 2)	//1.5 seconds

#ifdef DXX_MOVING_SOUND
// One-shot sounds at a place keep their pan and volume following the viewer while they play, like looping ones do,
// so a ship that turns hears the sound where it is now and not where it was when the sound began.
#define MOVING_SOUNDS 64
#define MOVING_MIN_SECONDS 0.02 // shorter sounds are over before a turn matters
static struct moving_sound {
	int channel;
	unsigned serial;
	short segnum;
	vms_vector pos;
	int rides;	// pos is an offset from the viewer: a hit on your own ship, which would otherwise be flown past at once
	fix max_volume, max_distance;
	fix cur_volume, target_volume, applied_volume;
	fix plateau_volume;	// 0, or the level a blast holds from right on top of it out to 3 cubes	// the volume glides from one level search to the next instead of jumping
	fix64 next_volume_time;	// the volume (a search through the level) is redone only now and then; the pan every frame
} Moving_sounds[MOVING_SOUNDS];

extern int get_int_arg(char *arg_name, int default_value); // misc/args.c
// The volume a sound gets from its distance falls off in a straight line; this bends it so close sounds stay loud and far ones
// get quieter: volume = max * (volume / max) ^ curve. -soundcurve N sets the curve in tenths (10 = the original straight line).
static fix moving_curve_volume( fix volume, fix max_volume )
{
	static float curve = -1.0f, close_gain = 1.0f, far_gain = 1.0f;
	float x, v;

	if ( curve < 0.0f ) {
		int n = get_int_arg( "-soundcurve", 14 );
		int c = get_int_arg( "-closeboost", 1 ), f = get_int_arg( "-farboost", 7 );	// dB added to close and to far sounds
		curve = ( n < 10 ? 10 : n > 40 ? 40 : n ) / 10.0f;
		close_gain = powf( 10.0f, ( c < 0 ? 0 : c > 12 ? 12 : c ) / 20.0f );
		far_gain = powf( 10.0f, ( f < 0 ? 0 : f > 12 ? 12 : f ) / 20.0f );
	}
	if ( volume <= 0 || max_volume <= 0 )
		return volume;
	x = (float)volume / (float)max_volume;
	if ( x > 1.0f ) return volume;
	v = (float)max_volume * powf( x, curve );
	// the lift goes from -closeboost dB for the closest to -farboost dB for the farthest
	v *= close_gain + ( far_gain - close_gain ) * ( 1.0f - x );
	return (fix)v;
}

// A sound behind the ship is a little quieter than one in front: up to -rearcut dB (default 2) straight behind, nothing at the sides.
static float moving_rear_factor( const vms_vector *to_sound )
{
	static float cut = -1.0f;
	fix d;

	if ( cut < 0.0f ) {
		int n = get_int_arg( "-rearcut", 0 );
		cut = 1.0f - powf( 10.0f, -(float)( n < 0 ? 0 : n > 12 ? 12 : n ) / 20.0f );
	}
	d = vm_vec_dot( &Viewer->orient.fvec, (vms_vector *)to_sound );
	if ( d >= 0 )
		return 1.0f;
	return 1.0f - cut * ( (float)-d / (float)F1_0 );
}

// Sounds played from the center and not following the ship's turns (explosions, the ship crash).
// Sounds the test build leaves exactly as the game has them: no curve, lifts, rear cut or following (the materialize sounds)
static int moving_sound_is_untouched( int org_soundnum )
{
	// D1 sounds 92 and 93 ("mtrl01", "mtrl02": the materialize sounds) and every explosion (11, 20, 21, 28, 30, 33)
	return org_soundnum == 92 || org_soundnum == 93 || org_soundnum == 11 || org_soundnum == 20 || org_soundnum == 21
		|| org_soundnum == 28 || org_soundnum == 30 || org_soundnum == SOUND_MINE_BLEW_UP;
}

extern int Digi_force_directional;	// set by fireball.c while a smart missile blast makes its sound
// Which sounds follow the ship's turns, the rest keep the direction they started with: the smart missile's blast and the homing missile
// and proximity mine blasts and wall hits (not the smart missile's children), other players' pickups, a robot materializing, and a
// proximity mine being dropped.
static int moving_secondary( void )	// a secondary (not the smart missile's children) is making the sound
{
	return Digi_follow_weapon == CONCUSSION_ID || Digi_follow_weapon == HOMING_ID || Digi_follow_weapon == PROXIMITY_ID
		|| Digi_follow_weapon == SMART_ID || Digi_follow_weapon == MEGA_ID;
}

static int moving_sound_follows( int org_soundnum )
{
	if ( Digi_follow_weapon == SMART_ID || Digi_follow_weapon == HOMING_ID || Digi_follow_weapon == PROXIMITY_ID )
		return 1;
	if ( Digi_follow_pickup || Digi_follow_door )
		return 1;
	return org_soundnum == Vclip[VCLIP_MORPHING_ROBOT].sound_num || org_soundnum == SOUND_DROP_BOMB;
}

static int moving_sound_is_flat( int org_soundnum )
{
	return org_soundnum == SOUND_PLAYER_HIT_WALL;	// the ship crashing into a wall: from the center, not following the turns
}

// Sounds that keep the direction they started with and do not follow the ship's turns (the blasts).
static int moving_sound_is_static( int org_soundnum )
{
	// "explosion 1" (explode1): the sounds D2's explode1 stands in for here, played from where they started
	return org_soundnum == 11 || org_soundnum == 20 || org_soundnum == 21 || org_soundnum == 28 || org_soundnum == 30
		|| org_soundnum == SOUND_MINE_BLEW_UP;	// (not "explosion 2", the exploding wall and reactor, sound 31: that one follows the turns)
}

extern int digi_mixer_channel_busy(int channel); // arch/sdl/digi_mixer.c
extern int digi_using_mixer(void);
static int moving_channel_playing( int channel )
{
	return digi_using_mixer() ? digi_mixer_channel_busy( channel ) : digi_is_channel_playing( channel );
}

static void moving_sound_add( int org_soundnum, int channel, short segnum, vms_vector *pos, fix max_volume, fix max_distance, int start_volume, fix plateau_volume )
{
	int i, soundnum = digi_xlat_sound( org_soundnum );

	if ( channel < 0 || soundnum < 0 || GameSounds[soundnum].freq <= 0 )
		return;
	if ( (double)GameSounds[soundnum].length / ((GameSounds[soundnum].bits == 16 ? 2 : 1) * GameSounds[soundnum].freq) < MOVING_MIN_SECONDS )
		return;
	for ( i = 0; i < MOVING_SOUNDS; i++ )	// a free slot, or one whose sound is over or replaced
		if ( Moving_sounds[i].channel < 0 || Moving_sounds[i].serial != digi_channel_serial( Moving_sounds[i].channel ) || !moving_channel_playing( Moving_sounds[i].channel ) )
			break;
	if ( i == MOVING_SOUNDS )
		return;
	Moving_sounds[i].channel = channel;
	Moving_sounds[i].serial = digi_channel_serial( channel );
	Moving_sounds[i].segnum = segnum;
	Moving_sounds[i].pos = *pos;
	Moving_sounds[i].rides = ( Digi_follow_pan == 2 );
	if ( Moving_sounds[i].rides )
		vm_vec_sub( &Moving_sounds[i].pos, pos, &Viewer->pos );
	Moving_sounds[i].max_volume = max_volume;
	Moving_sounds[i].max_distance = max_distance;
	Moving_sounds[i].cur_volume = Moving_sounds[i].target_volume = start_volume;
	Moving_sounds[i].applied_volume = -1;
	Moving_sounds[i].plateau_volume = plateau_volume;
	Moving_sounds[i].next_volume_time = 0;
}

static void moving_sounds_update( void )
{
	int i, volume, pan;
	fix64 now = timer_query();
	static int inited = 0;

	if ( !inited ) {
		extern int digi_mixer_equal_power;
		digi_mixer_equal_power = 1;	// the test build also evens out the loudness across the pan
		for ( i = 0; i < MOVING_SOUNDS; i++ )
			Moving_sounds[i].channel = -1;
		inited = 1;
	}
	{
		extern int digi_mixer_equal_power, digi_mixer_stock;
		digi_mixer_stock = digi_stock_sound();
		{
			extern int digi_mixer_demo_scan;
			if ( Newdemo_state != ND_STATE_PLAYBACK )
				digi_mixer_demo_scan = 0;
		}
		digi_mixer_equal_power = !digi_mixer_stock;
	}
	if ( !Viewer || !digi_seg_ok( Viewer->segnum ) )
		return;
	for ( i = 0; i < MOVING_SOUNDS; i++ ) {
		float rear = 1.0f;
		fix want;

		if ( Moving_sounds[i].channel < 0 )
			continue;
		if ( Moving_sounds[i].serial != digi_channel_serial( Moving_sounds[i].channel ) || !moving_channel_playing( Moving_sounds[i].channel ) ) {
			Moving_sounds[i].channel = -1;	// over, or the channel now plays another sound
			continue;
		}
		{	// pan: cheap, every frame, from where the sound is now relative to where the ship faces
			vms_vector to_sound;
			fix sinang, cosang;
			if ( Moving_sounds[i].rides ) {
				to_sound = Moving_sounds[i].pos;
				vm_vec_normalize_quick( &to_sound );
			} else
				vm_vec_normalized_dir_quick( &to_sound, &Moving_sounds[i].pos, &Viewer->pos );
			fix_sincos( vm_vec_delta_ang_norm( &Viewer->orient.rvec, &to_sound, &Viewer->orient.uvec ), &sinang, &cosang );
			if ( GameCfg.ReverseStereo ) cosang *= -1;
			digi_set_channel_pan( Moving_sounds[i].channel, ( cosang + F1_0 ) / 2 );
			rear = moving_rear_factor( &to_sound );
		}
		if ( Moving_sounds[i].plateau_volume < 0 )
			continue;	// pan only: the volume stays as the game made it
		if ( now >= Moving_sounds[i].next_volume_time ) {	// the level search, 3 times a second, gives the volume to glide to
			Moving_sounds[i].next_volume_time = now + F1_0 / 3;
			digi_get_sound_loc( &Viewer->orient, &Viewer->pos, Viewer->segnum, &Moving_sounds[i].pos, Moving_sounds[i].segnum, Moving_sounds[i].max_volume, &volume, &pan, Moving_sounds[i].max_distance );
			Moving_sounds[i].target_volume = moving_curve_volume( volume, Moving_sounds[i].max_volume );
			if ( Moving_sounds[i].plateau_volume > 0 && volume > 0 && vm_vec_dist( &Viewer->pos, &Moving_sounds[i].pos ) <= 3 * 20 * F1_0 )
				Moving_sounds[i].target_volume = Moving_sounds[i].plateau_volume;	// a blast is as loud on top of it as 3 cubes away
		}
		if ( Moving_sounds[i].cur_volume != Moving_sounds[i].target_volume ) {	// every frame: a step toward it, about a third of a second to get there
			fix k = FrameTime * 3, d = Moving_sounds[i].target_volume - Moving_sounds[i].cur_volume;
			if ( k > F1_0 ) k = F1_0;
			Moving_sounds[i].cur_volume += fixmul( d, k );
			if ( abs( Moving_sounds[i].target_volume - Moving_sounds[i].cur_volume ) < F1_0 / 256 )
				Moving_sounds[i].cur_volume = Moving_sounds[i].target_volume;
		}
		// the volume heard: the glided distance volume, lowered a little behind the ship, and scaled by the master sound volume
		// the way the mixer does at a sound's start (without it the sound jumps louder)
		want = (fix)( (float)Moving_sounds[i].cur_volume * rear );
		if ( digi_using_mixer() )
			want = fixmul( digi_volume, want );
		if ( want != Moving_sounds[i].applied_volume ) {
			Moving_sounds[i].applied_volume = want;
			digi_set_channel_volume( Moving_sounds[i].channel, want );
		}
	}
}
#endif

// A one-shot sound at a place, played from where the viewer is. A demo records it by place, so watching
// another player plays it from their point of view; older demos and v1 recordings keep the pan and volume.
void digi_play_sound_at( int org_soundnum, short segnum, vms_vector *pos, fix max_volume, fix max_distance )
{
	int volume, pan;
	// no usable place (or no listener): flat instead of reading a bad segment
	if ( !pos || !digi_seg_ok( segnum ) || !Viewer || !digi_seg_ok( Viewer->segnum ) ) {
		digi_play_sample( org_soundnum, max_volume );
		return;
	}
	if ( Newdemo_state == ND_STATE_RECORDING && newdemo_record_sound_at( org_soundnum, segnum, pos, max_volume, max_distance ) )
		Digi_sound_at_recorded = 1;
#ifdef DXX_MOVING_SOUND
	Loc_stock = moving_sound_is_untouched( org_soundnum );
#endif
	digi_get_sound_loc( &Viewer->orient, &Viewer->pos, Viewer->segnum, pos, segnum, max_volume, &volume, &pan, max_distance );
#ifdef DXX_MOVING_SOUND
	Loc_stock = 0;
	if ( digi_stock_sound() ) {	// demos and box off: the game's own volume and pan, no following or boosts
		digi_play_sample_3d( org_soundnum, pan, volume, 0 );
		Digi_sound_at_recorded = 0;
		return;
	}
	{	// opt-in test log (-soundlog 1): where a placed sound is, in cubes (20 units), and how loud the game made it
		static int on = -1, count = 0;
		extern int get_int_arg(char *arg_name, int default_value);
		extern void con_log_only(const char *fmt, ...);
		if ( on < 0 ) on = get_int_arg( "-soundlog", 0 ) ? 1 : 0;
		if ( on && count < 300 ) {
			count++;
			con_log_only( "SNDAT sound %d straight %.1f cubes, game volume %d%%, pan %d", org_soundnum, f2fl( vm_vec_dist( &Viewer->pos, pos ) ) / 20.0f, (int)( (float)volume * 100.0f / F1_0 ), pan >> 8 );
		}
	}
	float second_bolt = 1.0f;
	if ( Digi_laser_hit ) {	// two bolts at once are two sounds, each half
		volume /= 2;
	} else if ( moving_sound_is_untouched( org_soundnum ) && org_soundnum != 92 && org_soundnum != 93 ) {
		// the weapon hit and the explosion both make the sound: a copy of the same blast, at the same place (1 cube) within 20 ms, is not played
		static fix64 last_time = -F1_0;
		static vms_vector last_pos;
		static int last_sound = -1;
		fix64 t = timer_query();
		int twin = ( org_soundnum == last_sound && t - last_time < F1_0 / 50 && vm_vec_dist( &last_pos, pos ) < ( Digi_follow_weapon == PROXIMITY_ID ? F1_0 / 4 : 20 * F1_0 ) );
		last_sound = org_soundnum;
		last_time = t;
		last_pos = *pos;
		// fusion up close: its second bolt is heard too, quietly, for 3 dB more (one sound alone is already at full there)
		if ( twin && Digi_follow_weapon == FUSION_ID ) {
			float cubes = f2fl( vm_vec_dist( &Viewer->pos, pos ) ) / 20.0f;
			float part = cubes < 3.0f ? 1.0f : cubes > 10.0f ? 0.0f : ( 10.0f - cubes ) / 7.0f;
			if ( part > 0.0f ) {
				second_bolt = 0.41f * part;
				twin = 0;
			}
		}
		// the smart missile's fireball alone is already at full up close: its second copy is heard too, for 3 dB more
		if ( twin && Digi_follow_weapon == SMART_ID ) {
			second_bolt = 0.41f;
			twin = 0;
		}
		if ( twin ) {
			Digi_sound_at_recorded = 0;
			return;
		}
	}
	extern float digi_mixer_next_gain;
	if ( ( moving_secondary() && org_soundnum != 92 && org_soundnum != 93 && moving_sound_is_untouched( org_soundnum ) ) ) {
		// missile blasts 1 dB up, the smart missile's 6, and up to 1 dB more the farther off
		float far_part = (float)vm_vec_dist( &Viewer->pos, pos ) / ( (float)max_distance * 1.25f );
		if ( far_part > 1.0f ) far_part = 1.0f;
		digi_mixer_next_gain = powf( 10.0f, ( ( Digi_follow_weapon == SMART_ID ? 8.0f : 4.0f ) + far_part * 4.2f ) / 20.0f );
	}
	// primary wall hits come up: each laser bolt 4 dB (the two add up), the other primaries 3
	if ( Digi_laser_hit )
		digi_mixer_next_gain = 1.585f;
	else if ( Digi_follow_weapon == VULCAN_ID || Digi_follow_weapon == SPREADFIRE_ID || Digi_follow_weapon == PLASMA_ID || Digi_follow_weapon == FUSION_ID )
	{	// and up to 3 dB more by 10 cubes
		float far_part = (float)vm_vec_dist( &Viewer->pos, pos ) / ( (float)max_distance * 1.25f );
		digi_mixer_next_gain = ( Digi_follow_weapon == FUSION_ID ? 1.995f : 1.413f ) * powf( 10.0f, ( Digi_follow_weapon == SPREADFIRE_ID || Digi_follow_weapon == PLASMA_ID ? 0.0f : far_part > 1.0f ? 1.0f : far_part ) * 4.8f / 20.0f );
	}
	digi_mixer_next_gain *= second_bolt;
	if ( Digi_follow_weapon == PLASMA_ID ) {	// plasma wall hits down: 4 dB within 3 cubes, 6 dB from 10 cubes
		float cubes = f2fl( vm_vec_dist( &Viewer->pos, pos ) ) / 20.0f;
		float far_part = cubes < 3.0f ? 0.0f : cubes > 10.0f ? 1.0f : ( cubes - 3.0f ) / 7.0f;
		digi_mixer_next_gain *= powf( 10.0f, ( -4.0f - 2.0f * far_part ) / 20.0f );
	}
	if ( Digi_follow_weapon == SPREADFIRE_ID ) {	// spread wall hits down: 4.5 dB within 3 cubes, 5 dB from 10 cubes
		float cubes = f2fl( vm_vec_dist( &Viewer->pos, pos ) ) / 20.0f;
		float far_part = cubes < 3.0f ? 0.0f : cubes > 10.0f ? 1.0f : ( cubes - 3.0f ) / 7.0f;
		digi_mixer_next_gain *= powf( 10.0f, ( -4.5f - 0.5f * far_part ) / 20.0f );
	}
	if ( Digi_follow_weapon >= 0 && org_soundnum != 92 && org_soundnum != 93 ) {
		// every weapon's wall hit and blast, by distance (RETHINK): -8 dB up to 2 cubes, evenly to -20 at 14, silent at 15.
		// Heard dB at effects slider 5. A wall in the way keeps its muffling: the game's volume against what it is in the open.
		float cubes = f2fl( vm_vec_dist( &Viewer->pos, pos ) ) / 20.0f;
		float db = cubes <= 2.0f ? -8.0f : -8.0f - ( ( cubes < 14.0f ? cubes : 14.0f ) - 2.0f );
		fix open_volume = max_volume - fixdiv( vm_vec_dist( &Viewer->pos, pos ), ( max_distance * 5 ) / 4 );
		int pair = Digi_laser_hit && Digi_follow_weapon < 4;	// both laser bolts sound, each half
		float part = open_volume > 0 ? (float)volume * ( Digi_laser_hit ? 2.0f : 1.0f ) / (float)open_volume : 0.0f;
		int channel;
		if ( part > 1.0f ) part = 1.0f;
		if ( cubes > 14.0f ) part *= cubes >= 15.0f ? 0.0f : 15.0f - cubes;
		if ( pair ) part *= 0.5f;
		if ( Digi_follow_weapon == PLAYER_SMART_HOMING_ID || Digi_follow_weapon == ROBOT_SMART_HOMING_ID )
			part *= 0.708f;	// smart missile children 3 dB down, so the first blast is heard out
		if ( org_soundnum == 12 ) part *= 0.561f;	// "laser05", the sharp part of the smart blast, stays 5 dB under
		if ( second_bolt < 1.0f ) part *= Digi_follow_weapon == SMART_ID ? second_bolt : 0.0f;
		digi_mixer_next_gain = 1.0f;
		volume = (fix)( (float)F1_0 * 0.80f * powf( 10.0f, ( db + 8.0f ) / 20.0f ) * part );
		{	// missile blasts up 1 dB close and far; the smart missile 1.5 close and 2.5 at 14 (its children as before)
			float far_part = cubes <= 2.0f ? 0.0f : cubes >= 14.0f ? 1.0f : ( cubes - 2.0f ) / 12.0f;
			float up = 0.0f;
			if ( Digi_follow_weapon == SMART_ID )
				up = ( org_soundnum == 12 ? 1.5f : 2.0f ) + far_part;	// the fireball 0.5 over its laser05
			else if ( Digi_follow_weapon == CONCUSSION_ID || Digi_follow_weapon == HOMING_ID || Digi_follow_weapon == PROXIMITY_ID || Digi_follow_weapon == MEGA_ID )
				up = 1.0f;
			if ( Digi_follow_weapon == PROXIMITY_ID )
				up = far_part;	// proximity blasts: like the other wall hits up close
			if ( Digi_follow_weapon == FUSION_ID )
				up = 1.0f;	// fusion wall hits 1 dB up
			if ( Digi_follow_weapon == VULCAN_ID ) {
				extern int gauss_mode(void);
				if ( gauss_mode() )
					up = far_part - 1.0f;	// gauss wall hits 1 dB down close, as before at 14 cubes
			}
			volume = (fix)( (float)volume * powf( 10.0f, up / 20.0f ) );
		}
		channel = digi_play_sample_3d_ch( org_soundnum, pan, volume, 0 );
		moving_sound_add( org_soundnum, channel, segnum, pos, max_volume, max_distance, volume, -1 );
		Digi_sound_at_recorded = 0;
		return;
	}
	if ( org_soundnum == 92 || org_soundnum == 93 )
	{
		vms_vector to_spawn;
		fix d = vm_vec_normalized_dir_quick( &to_spawn, pos, &Viewer->pos );
		// spawn-in sounds 2 dB up, and 1 more straight ahead
		fix ahead = d > 0 ? vm_vec_dot( &Viewer->orient.fvec, &to_spawn ) : 0;
		digi_mixer_next_gain = 1.259f * ( ahead > 0 ? powf( 10.0f, (float)ahead / (float)F1_0 / 20.0f ) : 1.0f );
		if ( d < 20 * F1_0 )
			Digi_follow_pan = 2;	// your own: it stays with the ship, or flying off steps it to one side
	}
	if ( moving_sound_is_untouched( org_soundnum ) ) {	// the materialize sounds keep the volume the game gives them; a robot's follows the turns
		if ( Digi_follow_pan || Digi_laser_hit || Digi_follow_weapon == FUSION_ID || Digi_follow_weapon == SPREADFIRE_ID || Digi_follow_weapon == PLASMA_ID || moving_secondary() || (( org_soundnum == 92 || org_soundnum == 93 ) && moving_sound_follows( org_soundnum )) )
		{
			int c = digi_play_sample_3d_ch( org_soundnum, pan, volume, 0 );
			moving_sound_add( org_soundnum, c, segnum, pos, max_volume, max_distance, volume, -1 );
		}
		else
			digi_play_sample_3d( org_soundnum, pan, volume, 0 );
		if ( org_soundnum == 92 || org_soundnum == 93 ) Digi_follow_pan = 0;
		digi_mixer_next_gain = 1.0f;
		Digi_sound_at_recorded = 0;
		return;
	}
	volume = moving_curve_volume( volume, max_volume );
	if ( org_soundnum == 12 ) {	// "laser05", the sharp part that plays with a smart missile blast: -laser5cut dB down (default 6)
		static float l5_gain = -1.0f;
		if ( l5_gain < 0.0f ) {
			int c = get_int_arg( "-laser5cut", 6 );
			l5_gain = powf( 10.0f, -(float)( c < 0 ? 0 : c > 24 ? 24 : c ) / 20.0f );
		}
		volume = (fix)( (float)volume * l5_gain );
	}
	{
		vms_vector to_sound;
		fix start_volume = volume;
		vm_vec_normalized_dir_quick( &to_sound, pos, &Viewer->pos );
		volume = (fix)( (float)volume * moving_rear_factor( &to_sound ) );
		fix plateau = 0;
		if ( moving_sound_is_static( org_soundnum ) ) {	// level: a blast is as loud from right on top of it as at 3 cubes; the falling off starts beyond 3 cubes
			fix d = vm_vec_dist( &Viewer->pos, pos );
			fix three = max_volume - fixdiv( 3 * 20 * F1_0, ( max_distance * 5 ) / 4 );	// the game's own volume 3 cubes away
			if ( three < 0 ) three = 0;
			plateau = (fix)( (float)moving_curve_volume( three, max_volume ) * moving_rear_factor( &to_sound ) );
			if ( volume > 0 && d <= 3 * 20 * F1_0 )
				volume = plateau;
		}
		if ( Digi_no_jump && volume > F1_0 )
			volume = F1_0;
		if ( moving_sound_is_flat( org_soundnum ) ) {	// played from the center, 6 dB down (-flatcut), and not following the ship's turns
			static float flat_gain = -1.0f;
			if ( flat_gain < 0.0f ) {
				int c = get_int_arg( "-flatcut", 6 );
				flat_gain = powf( 10.0f, -(float)( c < 0 ? 0 : c > 24 ? 24 : c ) / 20.0f );
			}
			digi_play_sample_3d( org_soundnum, F1_0 / 2, (fix)( (float)volume * flat_gain ), 0 );
		} else if ( Digi_follow_pan || Digi_laser_hit || Digi_follow_weapon == FUSION_ID || Digi_follow_weapon == SPREADFIRE_ID || Digi_follow_weapon == PLASMA_ID || Digi_follow_weapon == CONCUSSION_ID || Digi_follow_weapon == MEGA_ID )
			moving_sound_add( org_soundnum, digi_play_sample_3d_ch( org_soundnum, pan, volume, 0 ), segnum, pos, max_volume, max_distance, start_volume, -1 );
		else if ( moving_sound_follows( org_soundnum ) )
			moving_sound_add( org_soundnum, digi_play_sample_3d_ch( org_soundnum, pan, volume, 0 ), segnum, pos, max_volume, max_distance, start_volume, plateau );
		else
			digi_play_sample_3d( org_soundnum, pan, volume, 0 );
	}
	digi_mixer_next_gain = 1.0f;
#else
	digi_play_sample_3d( org_soundnum, pan, volume, 0 );
#endif
	Digi_sound_at_recorded = 0;
}

int digi_link_sound_to_object3( int org_soundnum, short objnum, int forever, fix max_volume, fix  max_distance, int loop_start, int loop_end )
{

	int i,volume,pan;
	object * objp;
	int soundnum;

	soundnum = digi_xlat_sound(org_soundnum);

	if ( max_volume < 0 ) return -1;
//	if ( max_volume > F1_0 ) max_volume = F1_0;

	if (soundnum < 0 ) return -1;
	if (GameSounds[soundnum].data==NULL) {
		Int3();
		return -1;
	}
	if ((objnum<0)||(objnum>Highest_object_index))
		return -1;

	if ( !forever ) { 		// && GameSounds[soundnum - SOUND_OFFSET].length < SOUND_3D_THRESHHOLD)	{
		// Hack to keep sounds from building up...
		digi_play_sound_at( org_soundnum, Objects[objnum].segnum, &Objects[objnum].pos, max_volume, max_distance );
		return -1;
	}

	if ( Newdemo_state == ND_STATE_RECORDING )		{
		newdemo_record_link_sound_to_object3( org_soundnum, objnum, max_volume, max_distance, loop_start, loop_end );
	}

	for (i=0; i<MAX_SOUND_OBJECTS; i++ )
		if (SoundObjects[i].flags==0)
			break;

	if (i==MAX_SOUND_OBJECTS) {
		return -1;
	}

	SoundObjects[i].signature=next_signature++;
	SoundObjects[i].flags = SOF_USED | SOF_LINK_TO_OBJ;
	if ( forever )
		SoundObjects[i].flags |= SOF_PLAY_FOREVER;
	SoundObjects[i].link_type.obj.objnum = objnum;
	SoundObjects[i].link_type.obj.objsignature = Objects[objnum].signature;
	SoundObjects[i].max_volume = max_volume;
	SoundObjects[i].max_distance = max_distance;
	SoundObjects[i].volume = 0;
	SoundObjects[i].pan = 0;
	SoundObjects[i].soundnum = soundnum;
	SoundObjects[i].loop_start = loop_start;
	SoundObjects[i].loop_end = loop_end;

	if (Dont_start_sound_objects) { 		//started at level start

		SoundObjects[i].flags |= SOF_PERMANENT;
		SoundObjects[i].channel =  -1;
	}
	else {
		objp = &Objects[SoundObjects[i].link_type.obj.objnum];
		digi_get_sound_loc( &Viewer->orient, &Viewer->pos, Viewer->segnum,
                       &objp->pos, objp->segnum, SoundObjects[i].max_volume,
                       &SoundObjects[i].volume, &SoundObjects[i].pan, SoundObjects[i].max_distance );

		digi_start_sound_object(i);

		// If it's a one-shot sound effect, and it can't start right away, then
		// just cancel it and be done with it.
		if ( (SoundObjects[i].channel < 0) && (!(SoundObjects[i].flags & SOF_PLAY_FOREVER)) )    {
			SoundObjects[i].flags = 0;
			return -1;
		}
	}

	return SoundObjects[i].signature;
}

int digi_link_sound_to_object2( int org_soundnum, short objnum, int forever, fix max_volume, fix  max_distance )
{
	return digi_link_sound_to_object3( org_soundnum, objnum, forever, max_volume, max_distance, -1, -1 );
}


int digi_link_sound_to_object( int soundnum, short objnum, int forever, fix max_volume )
{
	return digi_link_sound_to_object2( soundnum, objnum, forever, max_volume, 256*F1_0  );
}

int digi_link_sound_to_pos2( int org_soundnum, short segnum, short sidenum, vms_vector * pos, int forever, fix max_volume, fix max_distance )
{

	int i, volume, pan;
	int soundnum;

	soundnum = digi_xlat_sound(org_soundnum);

	if ( max_volume < 0 ) return -1;
//	if ( max_volume > F1_0 ) max_volume = F1_0;

	if (soundnum < 0 ) return -1;
	if (GameSounds[soundnum].data==NULL) {
		Int3();
		return -1;
	}

	if ((segnum<0)||(segnum>Highest_segment_index))
		return -1;

	if ( !forever ) { 	//&& GameSounds[soundnum - SOUND_OFFSET].length < SOUND_3D_THRESHHOLD)	{
		// Hack to keep sounds from building up...
		digi_play_sound_at( org_soundnum, segnum, pos, max_volume, max_distance );
		return -1;
	}

	for (i=0; i<MAX_SOUND_OBJECTS; i++ )
		if (SoundObjects[i].flags==0)
			break;

	if (i==MAX_SOUND_OBJECTS) {
		return -1;
	}


	SoundObjects[i].signature=next_signature++;
	SoundObjects[i].flags = SOF_USED | SOF_LINK_TO_POS;
	if ( forever )
		SoundObjects[i].flags |= SOF_PLAY_FOREVER;
	SoundObjects[i].link_type.pos.segnum = segnum;
	SoundObjects[i].link_type.pos.sidenum = sidenum;
	SoundObjects[i].link_type.pos.position = *pos;
	SoundObjects[i].soundnum = soundnum;
	SoundObjects[i].max_volume = max_volume;
	SoundObjects[i].max_distance = max_distance;
	SoundObjects[i].volume = 0;
	SoundObjects[i].pan = 0;
	SoundObjects[i].loop_start = SoundObjects[i].loop_end = -1;

	if (Dont_start_sound_objects) {		//started at level start

		SoundObjects[i].flags |= SOF_PERMANENT;

		SoundObjects[i].channel =  -1;
	}
	else {

		digi_get_sound_loc( &Viewer->orient, &Viewer->pos, Viewer->segnum,
                       &SoundObjects[i].link_type.pos.position, SoundObjects[i].link_type.pos.segnum, SoundObjects[i].max_volume,
                       &SoundObjects[i].volume, &SoundObjects[i].pan, SoundObjects[i].max_distance );

		digi_start_sound_object(i);

		// If it's a one-shot sound effect, and it can't start right away, then
		// just cancel it and be done with it.
		if ( (SoundObjects[i].channel < 0) && (!(SoundObjects[i].flags & SOF_PLAY_FOREVER)) )    {
			SoundObjects[i].flags = 0;
			return -1;
		}
	}

	return SoundObjects[i].signature;
}

int digi_link_sound_to_pos( int soundnum, short segnum, short sidenum, vms_vector * pos, int forever, fix max_volume )
{
	return digi_link_sound_to_pos2( soundnum, segnum, sidenum, pos, forever, max_volume, F1_0 * 256 );
}

//if soundnum==-1, kill any sound
void digi_kill_sound_linked_to_segment( int segnum, int sidenum, int soundnum )
{
	int i,killed;

	if (soundnum != -1)
		soundnum = digi_xlat_sound(soundnum);


	killed = 0;

	for (i=0; i<MAX_SOUND_OBJECTS; i++ )	{
		if ( (SoundObjects[i].flags & SOF_USED) && (SoundObjects[i].flags & SOF_LINK_TO_POS) )	{
			if ((SoundObjects[i].link_type.pos.segnum == segnum) && (SoundObjects[i].link_type.pos.sidenum==sidenum) && (soundnum==-1 || SoundObjects[i].soundnum==soundnum ))	{
				if ( SoundObjects[i].channel > -1 )	{
					digi_stop_sound( SoundObjects[i].channel );
					N_active_sound_objects--;
				}
				SoundObjects[i].channel = -1;
				SoundObjects[i].flags = 0;	// Mark as dead, so some other sound can use this sound
				killed++;
			}
		}
	}
}

void digi_kill_sound_linked_to_object( int objnum )
{

	int i,killed;

	killed = 0;

	if ( Newdemo_state == ND_STATE_RECORDING )		{
		newdemo_record_kill_sound_linked_to_object( objnum );
	}

	for (i=0; i<MAX_SOUND_OBJECTS; i++ )	{
		if ( (SoundObjects[i].flags & SOF_USED) && (SoundObjects[i].flags & SOF_LINK_TO_OBJ ) )	{
			if (SoundObjects[i].link_type.obj.objnum == objnum)	{
				if ( SoundObjects[i].channel > -1 )	{
					digi_stop_sound( SoundObjects[i].channel );
					N_active_sound_objects--;
				}
				SoundObjects[i].channel = -1;
				SoundObjects[i].flags = 0;	// Mark as dead, so some other sound can use this sound
				killed++;
			}
		}
	}
}

//	John's new function, 2/22/96.
void digi_record_sound_objects()
{
	int i;

	for (i=0; i<MAX_SOUND_OBJECTS; i++ )	{
		if ( (SoundObjects[i].flags & SOF_USED)&&
		     (SoundObjects[i].flags & SOF_LINK_TO_OBJ)&&
		     (SoundObjects[i].flags & SOF_PLAY_FOREVER)
		   )
		{

			newdemo_record_link_sound_to_object3( digi_unxlat_sound(SoundObjects[i].soundnum), SoundObjects[i].link_type.obj.objnum,
				SoundObjects[i].max_volume, SoundObjects[i].max_distance, SoundObjects[i].loop_start, SoundObjects[i].loop_end );
		}
	}
}

int was_recording = 0;

void digi_sync_sounds()
{
	int i;
	int oldvolume, oldpan;

	if ( Newdemo_state == ND_STATE_RECORDING)	{
		if ( !was_recording )	{
			digi_record_sound_objects();
		}
		was_recording = 1;
	} else {
		was_recording = 0;
	}

#ifdef DXX_MOVING_SOUND
	moving_sounds_update();
#endif
	SoundQ_process();

	for (i=0; i<MAX_SOUND_OBJECTS; i++ )	{
		if ( SoundObjects[i].flags & SOF_USED )	{
			oldvolume = SoundObjects[i].volume;
			oldpan = SoundObjects[i].pan;

			if ( !(SoundObjects[i].flags & SOF_PLAY_FOREVER) )	{
			 	// Check if its done.
				if (SoundObjects[i].channel > -1 ) {
					if ( !digi_is_channel_playing(SoundObjects[i].channel) )	{
						digi_end_sound( SoundObjects[i].channel );
						SoundObjects[i].flags = 0;	// Mark as dead, so some other sound can use this sound
						N_active_sound_objects--;
						continue;		// Go on to next sound...
					}
				}
			}

			if ( SoundObjects[i].flags & SOF_LINK_TO_POS )	{
				digi_get_sound_loc( &Viewer->orient, &Viewer->pos, Viewer->segnum,
                                &SoundObjects[i].link_type.pos.position, SoundObjects[i].link_type.pos.segnum, SoundObjects[i].max_volume,
                                &SoundObjects[i].volume, &SoundObjects[i].pan, SoundObjects[i].max_distance );

			} else if ( SoundObjects[i].flags & SOF_LINK_TO_OBJ )	{
				object * objp;


				if ( Newdemo_state == ND_STATE_PLAYBACK )	{
					int objnum;
					objnum = newdemo_find_object( SoundObjects[i].link_type.obj.objsignature );
					if ( objnum > -1 )	{
						objp = &Objects[objnum];
					} else {
						objp = &Objects[0];
					}
				} else {
					objp = &Objects[SoundObjects[i].link_type.obj.objnum];
				}

				if ((objp->type==OBJ_NONE) || (objp->signature!=SoundObjects[i].link_type.obj.objsignature))	{
					// The object that this is linked to is dead, so just end this sound if it is looping.
					if ( SoundObjects[i].channel>-1 )	{
						if (SoundObjects[i].flags & SOF_PLAY_FOREVER)
							digi_stop_sound( SoundObjects[i].channel );
						else
							digi_end_sound( SoundObjects[i].channel );
						N_active_sound_objects--;
					}
					SoundObjects[i].flags = 0;	// Mark as dead, so some other sound can use this sound
					continue;		// Go on to next sound...
				} else {
					digi_get_sound_loc( &Viewer->orient, &Viewer->pos, Viewer->segnum,
	                                &objp->pos, objp->segnum, SoundObjects[i].max_volume,
                                   &SoundObjects[i].volume, &SoundObjects[i].pan, SoundObjects[i].max_distance );
				}
			}

			if (oldvolume != SoundObjects[i].volume) 	{
				if ( SoundObjects[i].volume < 1 )	{
					// Sound is too far away, so stop it from playing.

					if ( SoundObjects[i].channel>-1 )	{
						if (SoundObjects[i].flags & SOF_PLAY_FOREVER)
							digi_stop_sound( SoundObjects[i].channel );
						else
							digi_end_sound( SoundObjects[i].channel );
						N_active_sound_objects--;
						SoundObjects[i].channel = -1;
					}

					if (! (SoundObjects[i].flags & SOF_PLAY_FOREVER)) {
						SoundObjects[i].flags = 0;	// Mark as dead, so some other sound can use this sound
						continue;
					}

				} else {
					if (SoundObjects[i].channel<0)	{
						digi_start_sound_object(i);
					} else {
						digi_set_channel_volume( SoundObjects[i].channel, SoundObjects[i].volume );
					}
				}
			}

			if (oldpan != SoundObjects[i].pan) 	{
				if (SoundObjects[i].channel>-1)
					digi_set_channel_pan( SoundObjects[i].channel, SoundObjects[i].pan );
			}

		}
	}

#ifndef NDEBUG
//	digi_sound_debug();
#endif
}

void digi_pause_digi_sounds()
{

	int i;

	digi_pause_looping_sound();

	for (i=0; i<MAX_SOUND_OBJECTS; i++ )	{
		if ( (SoundObjects[i].flags & SOF_USED) && (SoundObjects[i].channel>-1) )	{
			digi_stop_sound( SoundObjects[i].channel );
			if (! (SoundObjects[i].flags & SOF_PLAY_FOREVER))
				SoundObjects[i].flags = 0;	// Mark as dead, so some other sound can use this sound
			N_active_sound_objects--;
			SoundObjects[i].channel = -1;
		}
	}

	digi_stop_all_channels();
	SoundQ_pause();
}

void digi_resume_digi_sounds()
{
	digi_sync_sounds();	//don't think we really need to do this, but can't hurt
	digi_unpause_looping_sound();
}

// Called by the code in digi.c when another sound takes this sound object's
// slot because the sound was done playing.
void digi_end_soundobj(int i)
{
	Assert( SoundObjects[i].flags & SOF_USED );
	Assert( SoundObjects[i].channel > -1 );

	N_active_sound_objects--;
	SoundObjects[i].channel = -1;
}

void digi_stop_digi_sounds()
{
	int i;

	digi_stop_looping_sound();

	for (i=0; i<MAX_SOUND_OBJECTS; i++ )	{
		if ( SoundObjects[i].flags & SOF_USED )	{
			if ( SoundObjects[i].channel > -1 )	{
				digi_stop_sound( SoundObjects[i].channel );
				N_active_sound_objects--;
			}
			SoundObjects[i].flags = 0;	// Mark as dead, so some other sound can use this sound
		}
	}

	digi_stop_all_channels();
	SoundQ_init();
}

#ifndef NDEBUG
int verify_sound_channel_free( int channel )
{
	int i;
	for (i=0; i<MAX_SOUND_OBJECTS; i++ )	{
		if ( SoundObjects[i].flags & SOF_USED )	{
			if ( SoundObjects[i].channel == channel )	{
				Int3();	// Get John!
			}
		}
	}
	return 0;
}

void digi_sound_debug()
{
	int i;
	int n_active_sound_objs=0;
	int n_sound_objs=0;

	for (i=0; i<MAX_SOUND_OBJECTS; i++ )	{
		if ( SoundObjects[i].flags & SOF_USED ) 	{
			n_sound_objs++;
			if ( SoundObjects[i].channel > -1 )
				n_active_sound_objs++;
		}
	}
	digi_debug();
}
#endif

typedef struct sound_q {
	fix64 time_added;
	int soundnum;
} sound_q;

#define MAX_Q 32
#define MAX_LIFE F1_0*30		// After being queued for 30 seconds, don't play it
sound_q SoundQ[MAX_Q];
int SoundQ_head, SoundQ_tail, SoundQ_num;
int SoundQ_channel;

void SoundQ_init()
{
	SoundQ_head = SoundQ_tail = 0;
	SoundQ_num = 0;
	SoundQ_channel = -1;
}

void SoundQ_pause()
{
	SoundQ_channel = -1;
}

void SoundQ_end()
{
	// Current playing sound is stopped, so take it off the Queue
	SoundQ_head = (SoundQ_head+1);
	if ( SoundQ_head >= MAX_Q ) SoundQ_head = 0;
	SoundQ_num--;
	SoundQ_channel = -1;
}

void SoundQ_process()
{
	if ( SoundQ_channel > -1 )	{
		if ( digi_is_channel_playing(SoundQ_channel) )
			return;
		SoundQ_end();
	}

	while ( SoundQ_head != SoundQ_tail )	{
		sound_q * q = &SoundQ[SoundQ_head];

		if ( q->time_added+MAX_LIFE > timer_query() )	{
			SoundQ_channel = digi_start_sound(q->soundnum, F1_0+1, 0xFFFF/2, 0, -1, -1, -1 );
			return;
		} else {
			// expired; remove from Queue
	  		SoundQ_end();
		}
	}
}


void digi_start_sound_queued( short soundnum, fix volume )
{
	int i;

	soundnum = digi_xlat_sound(soundnum);

	if (soundnum < 0 ) return;

	i = SoundQ_tail+1;
	if ( i>=MAX_Q ) i = 0;

	// Make sure its loud so it doesn't get cancelled!
	if ( volume < F1_0+1 )
		volume = F1_0 + 1;

	if ( i != SoundQ_head )	{
		SoundQ[SoundQ_tail].time_added = timer_query();
		SoundQ[SoundQ_tail].soundnum = soundnum;
		SoundQ_num++;
		SoundQ_tail = i;
	}

	// Try to start it!
	SoundQ_process();
}

