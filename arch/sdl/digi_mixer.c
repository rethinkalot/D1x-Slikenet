/*
 * This is an alternate backend for the sound effect system.
 * It uses SDL_mixer to provide a more reliable playback,
 * and allow processing of multiple audio formats.
 *
 * This file is based on the original D1X arch/sdl/digi.c
 *
 *  -- MD2211 (2006-10-12)
 */

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include <SDL.h>
#include <SDL_audio.h>
#include <SDL_mixer.h>

#include "pstypes.h"
#include "dxxerror.h"
#include "sounds.h"
#include "digi.h"
#include "digi_mixer.h"
#include "digi_mixer_music.h"
#include <math.h>

// Left/right split of a sound. The usual one (255-pan, pan) is a pan law of -6 dB: a hard side gets full volume in the near ear,
// the center half in each ear.
// With digi_mixer_equal_power set (the name is kept from an earlier try) the center level per ear is set with -panlaw N
// (default 3): N dB under full, so 3 keeps the whole sound equally loud as it swings from front to side, 0 gives the center the full level in both ears, 6 is the usual law above.
// The near ear is never above full, and the far ear fades out toward a hard side.
extern int get_int_arg(char *arg_name, int default_value); // misc/args.c
int digi_mixer_equal_power = 0;
int digi_mixer_demo_scan = 0;	// 1: a demo is fast forwarding, sounds at half; 2: rewinding, at a fifth (its replayed sounds pile up)
int digi_mixer_stock = 0;	// a demo is playing: normal Descent levels
static float mixer_all_gain(void)	// -allboost N: every effect N dB up, up to the mixer's top
{
	static float g = -1.0f;
	if (g < 0.0f) {
		int n = get_int_arg("-allboost", 1);
		g = powf(10.0f, (float)(n < 0 ? 0 : n > 6 ? 6 : n) / 20.0f);
	}
	return digi_mixer_stock ? 1.0f : g;
}

// one sound louder or softer: the caller sets the gain around the call that starts it, and the channel keeps it
float digi_mixer_next_gain = 1.0f;
static float channel_gain[64];

static void mixer_set_panning(int channel, int mix_pan)
{
	if (digi_mixer_equal_power) {
		static float c = -1.0f;
		float p = (float)mix_pan / 255.0f, l, r;
		if (c < 0.0f) {
			int n = get_int_arg("-panlaw", 3);
			c = powf(10.0f, -(float)(n < 0 ? 0 : n > 24 ? 24 : n) / 20.0f);
		}
		l = c * 2.0f * (1.0f - p);
		r = c * 2.0f * p;
		if (l > 1.0f) l = 1.0f;
		if (r > 1.0f) r = 1.0f;
		{	// a sound off to one side keeps some level in the far ear: -farear N dB under full (default 8), or it sounds weak from the sides
			static float floor = -1.0f;
			if (floor < 0.0f) {
				int n = get_int_arg("-farear", 6);
				floor = powf(10.0f, -(float)(n < 3 ? 3 : n > 60 ? 60 : n) / 20.0f);
			}
			if (l < floor) l = floor;
			if (r < floor) r = floor;
		}
		Mix_SetPanning(channel, (Uint8)(255.0f * l + 0.5f), (Uint8)(255.0f * r + 0.5f));
	} else
		Mix_SetPanning(channel, 255 - mix_pan, mix_pan);
}
#include "console.h"
#include "config.h"
#include "args.h"

#include "fix.h"
#include "gr.h" // needed for piggy.h
#include "piggy.h"

#define MIX_DIGI_DEBUG 0
#define MIX_OUTPUT_FORMAT	AUDIO_S16
#define MIX_OUTPUT_CHANNELS	2

#define MAX_SOUND_SLOTS 64
#define SOUND_BUFFER_SIZE 2048 // about 46 ms at 44.1 kHz
#define MIN_VOLUME 10

static int digi_initialised = 0;
static int digi_max_channels = MAX_SOUND_SLOTS;
static inline int fix2byte(fix f) { return f < 0 ? 0 : f >= 65536 ? 255 : f / 256; }
Mix_Chunk SoundChunks[MAX_SOUNDS];
ubyte channels[MAX_SOUND_SLOTS];

#ifdef __linux__
static int digi_mixer_check_soundfont(const char *path, void *data)
{
	FILE *file = fopen(path, "r");
	if (!file)
		return 0;
	fclose(file);
	return 1;
}
#endif

/* Initialise audio */
int digi_mixer_init()
{
	digi_sample_rate = SAMPLE_RATE_44K;

	if (MIX_DIGI_DEBUG) con_printf(CON_DEBUG,"digi_init %d (SDL_Mixer)\n", MAX_SOUNDS);
	if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) Error("SDL audio initialisation failed: %s.", SDL_GetError());

	#ifdef __linux__
	// Use the soundfont in the AppImage if no other sound font specified
	Mix_Init(0); // hack to set soundfont_paths on Debian patched SDL-mixer
	if (!Mix_EachSoundFont(digi_mixer_check_soundfont, NULL) && getenv("APPDIR"))
	{
		char soundfonts[PATH_MAX];
		snprintf(soundfonts, sizeof(soundfonts),
			"%s/usr/share/sounds/sf3/default-GM.sf3", getenv("APPDIR"));
		Mix_SetSoundFonts(soundfonts);
	}
	#endif

	if (Mix_OpenAudio(digi_sample_rate, MIX_OUTPUT_FORMAT, MIX_OUTPUT_CHANNELS, SOUND_BUFFER_SIZE))
	{
		//edited on 10/05/98 by Matt Mueller - should keep running, just with no sound.
		con_printf(CON_URGENT,"\nError: Couldn't open audio: %s\n", SDL_GetError());
		GameArg.SndNoSound = 1;
		return 1;
	}

	digi_max_channels = Mix_AllocateChannels(digi_max_channels);
	memset(channels, 0, MAX_SOUND_SLOTS);
	Mix_Pause(0);

	digi_initialised = 1;

	digi_mixer_set_digi_volume( (GameCfg.DigiVolume*32768)/8 );

	return 0;
}

/* Shut down audio */
void digi_mixer_close() {
	if (MIX_DIGI_DEBUG) con_printf(CON_DEBUG,"digi_close (SDL_Mixer)\n");
	if (!digi_initialised) return;
	digi_initialised = 0;
	Mix_CloseAudio();
}

/* channel management */
int digi_mixer_find_channel()
{
	int i;
	for (i = 0; i < digi_max_channels; i++)
		if (channels[i] == 0)
			return i;
	return -1;
}

void digi_mixer_free_channel(int channel_num)
{
	channels[channel_num] = 0;
}

/*
 * Play-time conversion. Performs output conversion only once per sound effect used.
 * Once the sound sample has been converted, it is cached in SoundChunks[]
 */
void mixdigi_convert_sound(int i)
{
	SDL_AudioCVT cvt;
	Uint8 *data = GameSounds[i].data;
	Uint32 dlen = GameSounds[i].length;
	int freq = GameSounds[i].freq;
	//int bits = GameSounds[i].bits;

	if (SoundChunks[i].abuf) return; //proceed only if not converted yet

	if (data)
	{
		if (MIX_DIGI_DEBUG) con_printf(CON_DEBUG,"converting %d (%d)\n", i, dlen);
		// 8-bit unsigned (the original sounds) or 16-bit signed (HD replacements), mono, at the sound's own rate
		SDL_BuildAudioCVT(&cvt, GameSounds[i].bits == 16 ? AUDIO_S16LSB : AUDIO_U8, 1, freq, MIX_OUTPUT_FORMAT, MIX_OUTPUT_CHANNELS, digi_sample_rate);

		cvt.buf = malloc(dlen * cvt.len_mult);
		cvt.len = dlen;
		memcpy(cvt.buf, data, dlen);
		if (SDL_ConvertAudio(&cvt)) con_printf(CON_DEBUG,"conversion of %d failed\n", i);

		SoundChunks[i].abuf = cvt.buf;
		SoundChunks[i].alen = cvt.len_cvt;
		SoundChunks[i].allocated = 1;
		SoundChunks[i].volume = 128; // Max volume = 128
	}
}

// Volume 0-F1_0
int digi_mixer_start_sound(short soundnum, fix volume, int pan, int looping, int loop_start, int loop_end, int soundobj)
{
	int mix_vol = fix2byte((fix)(fixmul(digi_volume, volume) * mixer_all_gain()));
	int mix_pan = fix2byte(pan);
	int mix_loop = looping * -1;
	int channel;

	if (!digi_initialised) return -1;
	Assert(GameSounds[soundnum].data != (void *)-1);

	mixdigi_convert_sound(soundnum);

	if (MIX_DIGI_DEBUG) con_printf(CON_DEBUG,"digi_start_sound %d, volume %d, pan %d (start=%d, end=%d)\n", soundnum, mix_vol, mix_pan, loop_start, loop_end);

	channel = digi_mixer_find_channel();
	if (channel == -1)
		return -1;

	Mix_PlayChannel(channel, &(SoundChunks[soundnum]), mix_loop);
	mixer_set_panning(channel, mix_pan);
	if (digi_mixer_stock)
		digi_mixer_next_gain = digi_mixer_demo_scan == 2 ? 0.2f : digi_mixer_demo_scan ? 0.5f : 1.0f;
	channel_gain[channel] = digi_mixer_next_gain;
	if (volume > F1_0)
		mix_vol = fix2byte((fix)(F1_0 * digi_mixer_next_gain));
	else
		mix_vol = fix2byte((fix)(fixmul(digi_volume, volume) * mixer_all_gain() * digi_mixer_next_gain));
	Mix_SetDistance(channel, 255-mix_vol);
	channels[channel] = 1;
	Mix_ChannelFinished(digi_mixer_free_channel);

	return channel;
}

void digi_mixer_set_channel_volume(int channel, int volume)
{
	int mix_vol = fix2byte((fix)(volume * mixer_all_gain() * channel_gain[channel]));
	if (!digi_initialised) return;
	Mix_SetDistance(channel, 255-mix_vol);
}

void digi_mixer_set_channel_pan(int channel, int pan)
{
	int mix_pan = fix2byte(pan);
	mixer_set_panning(channel, mix_pan);
}

void digi_mixer_stop_sound(int channel)
{
	if (!digi_initialised) return;
	if (MIX_DIGI_DEBUG) con_printf(CON_DEBUG,"digi_stop_sound %d\n", channel);
	Mix_HaltChannel(channel);
	channels[channel] = 0;
}

void digi_mixer_end_sound(int channel)
{
	digi_mixer_stop_sound(channel);
	channels[channel] = 0;
}

void digi_mixer_set_digi_volume( int dvolume )
{
	digi_volume = dvolume;
	if (!digi_initialised) return;
	Mix_Volume(-1, fix2byte(dvolume));
}

int digi_mixer_is_sound_playing(int soundno) { return 0; }
int digi_mixer_is_channel_playing(int channel) { return 0; }
// Real answer for the moving one-shot sounds (the function above is a stub); channels[] is set at start and cleared when SDL_mixer reports the channel finished
int digi_mixer_channel_busy(int channel) { return (channel >= 0 && channel < MAX_SOUND_SLOTS) ? channels[channel] : 0; }

void digi_mixer_reset() {}

// Stop every sound and drop the converted copies, so the next play converts GameSounds[] again
void digi_mixer_flush_sounds()
{
	int i;

	if (!digi_initialised) return;
	digi_mixer_stop_all_channels();
	for (i = 0; i < MAX_SOUNDS; i++)
		if (SoundChunks[i].abuf)
		{
			free(SoundChunks[i].abuf);
			SoundChunks[i].abuf = NULL;
		}
}
void digi_mixer_stop_all_channels()
{
	Mix_HaltChannel(-1);
	memset(channels, 0, MAX_SOUND_SLOTS);
}

extern void digi_end_soundobj(int channel);

 //added on 980905 by adb to make sound channel setting work
void digi_mixer_set_max_channels(int n) { }
int digi_mixer_get_max_channels() { return digi_max_channels; }
// end edit by adb


#ifndef NDEBUG
void digi_mixer_debug() {}
#endif
