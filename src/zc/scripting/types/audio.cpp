#include "zc/scripting/types/audio.h"

#include "advanced_music.h"
#include "base/check.h"
#include "components/zasm/defines.h"
#include "core/qrs.h"
#include "music_playback.h"
#include "zc/ffscript.h"
#include "zc/replay.h"
#include "zc/scripting/arrays.h"
#include "zc/scripting/common.h"
#include "zc/scripting/zasm_check.h"
#include "zc/zelda.h"

#include <optional>

extern refInfo *ri;
extern int32_t sarg1;
extern int32_t sarg2;

namespace {

void do_setMIDI_volume(int32_t m)
{
	master_volume(-1,(vbound(m,0,255)));
}
void do_setMusic_volume(int32_t m)
{
	emusic_volume = vbound(m,0,255);
}
void do_setDIGI_volume(int32_t m)
{
	master_volume((vbound(m,0,255)),-1);
}
void do_setSFX_volume(int32_t m)
{
	sfx_volume = m;
}
void do_setSFX_pan(int32_t m)
{
	pan_style = vbound(m,0,3);
}
int32_t do_getMIDI_volume()
{
	return ((int32_t)midi_volume);
}
int32_t do_getMusic_volume()
{
	return ((int32_t)emusic_volume);
}
int32_t do_getDIGI_volume()
{
	return ((int32_t)digi_volume);
}
int32_t do_getSFX_volume()
{
	return ((int32_t)sfx_volume);
}
int32_t do_getSFX_pan()
{
	return ((int32_t)pan_style);
}

}

int32_t audio_get_register(int32_t reg)
{
	int32_t ret = 0;

	switch (reg)
	{
		case AUDIOPAN:
		{
			ret = do_getSFX_pan() * 10000;
			break;
		}
		case ENGINE_MUSIC_ACTIVE:
			ret = engine_music_active ? 10000 : 0;
			break;
		case GETMIDI:
			ret=(currmidi-MIDIOFFSET_ZSCRIPT)*10000;
			break;
		case MUSICUPDATECOND:
		{
			ret = ((byte)FFCore.music_update_cond) * 10000;
			break;
		}
		case NUM_MUSICS:
			ret = quest_music.size() * 10000;
			break;

		default:
			ZASM_NOTREACHED();
	}

	return ret;
}

void audio_set_register(int32_t reg, int32_t value)
{
	switch (reg)
	{
		case AUDIOPAN:
		{
			if ( !(FFCore.coreflags&FFCORE_SCRIPTED_PANSTYLE) ) 
			{
				FFCore.usr_panstyle = do_getSFX_pan();
				FFCore.SetFFEngineFlag(FFCORE_SCRIPTED_PANSTYLE,true);
			}
			do_setSFX_pan(value/10000);
			break;
		}
		case MUSICUPDATECOND:
		{
			FFCore.music_update_cond = vbound(value / 10000, 0, 255);
			break;
		}

		default:
			ZASM_NOTREACHED();
	}
}

// Audio arrays.

static ArrayRegistrar AUDIOVOLUME_registrar(AUDIOVOLUME, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return 4; },
		[](int, int index){
			switch (index)
			{
				case 0: //midi volume
					return do_getMIDI_volume();
				case 1: //digi volume
					return do_getDIGI_volume();
				case 2: //emh music volume
					return do_getMusic_volume();
				case 3: //sfx volume
					return do_getSFX_volume();
				default: ZASM_NOTREACHED();
			}
		},
		[](int, int index, int value){
			if (!get_qr(qr_OLD_SCRIPT_VOLUME))
				return false;

			switch (index)
			{
				case 0: //midi volume
				{
					if ( !(FFCore.coreflags&FFCORE_SCRIPTED_MIDI_VOLUME) ) 
					{
						FFCore.usr_midi_volume = do_getMIDI_volume();
						FFCore.SetFFEngineFlag(FFCORE_SCRIPTED_MIDI_VOLUME,true);
					}
					do_setMIDI_volume(value);
					break;
				}
				case 1: //digi volume
				{
					if ( !(FFCore.coreflags&FFCORE_SCRIPTED_DIGI_VOLUME) ) 
					{
						FFCore.usr_digi_volume = do_getDIGI_volume();
						FFCore.SetFFEngineFlag(FFCORE_SCRIPTED_DIGI_VOLUME,true);
					}
					do_setDIGI_volume(value);
					break;
				}
				case 2: //emh music volume
				{
					if ( !(FFCore.coreflags&FFCORE_SCRIPTED_MUSIC_VOLUME) ) 
					{
						FFCore.usr_music_volume = do_getMusic_volume();
						FFCore.SetFFEngineFlag(FFCORE_SCRIPTED_MUSIC_VOLUME,true);
					}
					do_setMusic_volume(value);
					break;
				}
				case 3: //sfx volume
				{
					if ( !(FFCore.coreflags&FFCORE_SCRIPTED_SFX_VOLUME) ) 
					{
						FFCore.usr_sfx_volume = do_getSFX_volume();
						FFCore.SetFFEngineFlag(FFCORE_SCRIPTED_SFX_VOLUME,true);
					}
					do_setSFX_volume(value);
					break;
				}
				default: ZASM_NOTREACHED();
			}

			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar MUSICUPDATEFLAGS_registrar(MUSICUPDATEFLAGS, []{
	static ScriptingArray_GlobalComputed<bool> impl(
		[](int){ return 2; },
		[](int, int index) -> bool {
			return (FFCore.music_update_flags >> index) & 1;
		},
		[](int, int index, bool value){
			SETFLAG(FFCore.music_update_flags, 1 << index, value);
			return true;
		}
	);
	impl.setMul10000(true);
	return &impl;
}());

void do_sfx(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkSFXID(ID) != SH::_NoError)
		return;
		
	sfx(ID);
}

static void do_sound_op(const bool v, void (*op)(int32_t))
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	if (BC::checkSFXID(ID) == SH::_NoError)
		op(ID);
}

void do_end_sound(const bool v)
{
	do_sound_op(v, stop_sfx);
}

void do_pause_sound(const bool v)
{
	do_sound_op(v, pause_sfx);
}

void do_resume_sound(const bool v)
{
	do_sound_op(v, resume_sfx);
}

void do_sfx_ex(const bool restart)
{
	int32_t ID = SH::read_stack(ri->sp + 4) / 10000;
	zfix vol = vbound(zslongToFix(SH::read_stack(ri->sp + 3)), 0_zf, 100_zf);
	int32_t pan = vbound(SH::read_stack(ri->sp + 2)/10000 + 128, 0, 255);
	int32_t freq = SH::read_stack(ri->sp + 1);
	bool loop = SH::read_stack(ri->sp) / 10000;

	if (BC::checkSFXID(ID) != SH::_NoError)
		return;

	if (!restart && !sfx_is_allocated(ID))
		return;
	
	try
	{
		sfx_ex(ID, pan, loop, restart, vol, freq);
	}
	catch (zcsfx_exception const& e)
	{
		scripting_log_error_with_context("Failed to play SFX! Error: %s", e.what());
	}
}

static int get_sfx_completion()
{
	int32_t ID = get_register(sarg1) / 10000;
	if (unsigned(ID-1) >= quest_sounds.size())
		return -10000;
	auto& sound = quest_sounds[ID-1];
	if (!sound.is_playing())
		return -10000;

	uint sample_pos = sound.get_pos();
	uint32_t sample_length = sound.get_len();
	uint64_t res = ((uint64_t)sample_pos * 10000 * 100) / sample_length;
	return int32_t(res);
}

void do_get_sfx_completion()
{
	int32_t ID = get_register(sarg1) / 10000;
	if (replay_is_active())
		replay_step_comment(fmt::format("ID {}", ID));
	int32_t value = replay_get_state(ReplayStateType::SfxPosition, get_sfx_completion);
	set_register(sarg1, value);
}

void do_midi(bool v)
{
	int32_t MIDI = SH::get_arg(sarg1, v) / 10000;
	
	if(MIDI == 0)
		music_stop();
	else
		jukebox(MIDI + MIDIOFFSET_ZSCRIPT);
}

void do_enh_music(bool v)
{
	int32_t arrayptr = SH::get_arg(sarg1, v);
	int32_t track = (SH::get_arg(sarg2, v) / 10000)-1;
	
	if(arrayptr == 0)
		music_stop();
	else // Pointer to a string..
	{
		string filename_str;
		char filename_char[256];
		bool ret;
		ArrayH::getString(arrayptr, filename_str, 256);
		strncpy(filename_char, filename_str.c_str(), 255);
		filename_char[255]='\0';
		ret=try_zcmusic(filename_char, qstpath, track, -1000, get_emusic_volume());
		set_register(sarg2, ret ? 10000 : 0);
	}
}

void do_enh_music_crossfade()
{
	int32_t arrayptr = SH::read_stack(ri->sp + 5);
	int32_t track = SH::read_stack(ri->sp + 4) / 10000;
	int32_t fadeoutframes = zc_max(SH::read_stack(ri->sp + 3) / 10000, 0);
	int32_t fadeinframes = zc_max(SH::read_stack(ri->sp + 2) / 10000, 0);
	int32_t fademiddleframes = SH::read_stack(ri->sp + 1) / 10000;
	int32_t startpos = SH::read_stack(ri->sp);

	if (arrayptr == 0)
	{
		bool ret = play_enh_music_crossfade(NULL, qstpath, track, get_emusic_volume(), fadeoutframes, fadeinframes, fademiddleframes, startpos);
		SET_D(rEXP1, ret ? 10000 : 0);
	}
	else
	{
		string filename_str;
		char filename_char[256];
		ArrayH::getString(arrayptr, filename_str, 256);
		strncpy(filename_char, filename_str.c_str(), 255);
		filename_char[255] = '\0';
		bool ret = play_enh_music_crossfade(filename_char, qstpath, track, get_emusic_volume(), fadeoutframes, fadeinframes, fademiddleframes, startpos, true);
		SET_D(rEXP1, ret ? 10000 : 0);
	}
}

std::optional<int32_t> audio_run_command(word command)
{
	switch (command)
	{
		case GETMUSICDATABYNAME:	FFCore.do_getmusicdatabyname(); break;

		case PLAYSOUNDR:
			do_sfx(false);
			break;

		case PLAYSOUNDV:
			do_sfx(true);
			break;

		case ADJUSTSFXVOLUMER: FFCore.do_adjustsfxvolume(false); break;

		case ADJUSTSFXVOLUMEV: FFCore.do_adjustsfxvolume(true); break;	

		case ADJUSTVOLUMER: FFCore.do_adjustvolume(false); break;

		case ADJUSTVOLUMEV: FFCore.do_adjustvolume(true); break;

		case PLAYMIDIR:
			do_midi(false);
			break;

		case PLAYMIDIV:
			do_midi(true);
			break;

		case PLAYENHMUSIC:
			do_enh_music(false);
			break;

		case ENDSOUNDR:
			do_end_sound(false);
			break;

		case ENDSOUNDV:
			do_end_sound(true);
			break;

		case PAUSESOUNDR:
			do_pause_sound(false);
			break;

		case PAUSESOUNDV:
			do_pause_sound(true);
			break;

		case RESUMESOUNDR:
			do_resume_sound(false);
			break;

		case RESUMESOUNDV:
			do_resume_sound(true);
			break;

		case PAUSESFX:
		{
			int32_t sound = GET_D(rINDEX)/10000;
			pause_sfx(sound);
			
		}
		break;

		case RESUMESFX:
		{
			int32_t sound = GET_D(rINDEX)/10000;
			resume_sfx(sound);
		}
		break;

		case ADJUSTSFX:
		{
			do_sfx_ex(false);
		}
		break;

		case PLAYSOUNDEX:
		{
			do_sfx_ex(true);
		}
		break;

		case GETSFXCOMPLETION:
		{
			do_get_sfx_completion();
		}
		break;

		case CONTINUESFX:
		{
			int32_t sound = GET_D(rINDEX)/10000;
			//Backend::sfx->cont_sfx(sound);
			
			//! cont_sfx was not ported to the new back end!!!
			// I believe this restarted the loop. 
			resume_sfx(sound);
			//What was the old instruction, again? Did it exist? -Z
			//continue_sfx(sound);
		}
		break;	

		
		/*

		case STOPITEMSOUND:
			void stop_item_sfx(int32_t family)
		*/

		// Note: these have never worked.
		case PAUSEMUSIC:
			//What was the instruction prior to adding backends?
			//! The pauseAll() function pauses sfx, not music, so this instruction is not doing what I intended. -Z
			//Check AllOff() -Z
			//zcmusic_pause(ZCMUSIC* zcm, int32_t pause); is in zcmusic.h
			// midi_paused = true; 
			//pause_all_sfx();
		
			//Backend::sfx->pauseAll();
			break;

		case RESUMEMUSIC:
			//What was the instruction prior to adding backends?
			//Check AllOff() -Z
			//resume_all_sfx();
			// midi_paused = false; 
			//Backend::sfx->resumeAll();
			break;

		case PLAYENHMUSICEX:
			// DEPRECATED
			do_enh_music(false);
			break;

		case GETENHMUSICPOS:
			FFCore.do_get_music_position();
			break;

		case SETENHMUSICPOS:
			FFCore.do_set_music_position(false);
			break;

		case SETENHMUSICSPEED:
			FFCore.do_set_music_speed(false);
			break;

		case GETENHMUSICLEN:
			FFCore.do_get_music_length();
			break;

		case SETENHMUSICLOOP:
			FFCore.do_set_music_loop();
			break;

		case ENHCROSSFADE:
			do_enh_music_crossfade();
			break;

		case LOADMUSICDATA:
		{
			auto val = get_register(sarg1)/10000;
			if (val && unsigned(val-1) >= quest_music.size())
			{
				Z_scripterrlog("Tried to load invalid musicdata index '%d'\n", val);
				val = 0; // return null pointer
			}
			ri->musicref() = SET_D(rEXP1, val);
			break;
		}

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}
