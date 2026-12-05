#pragma once

#include <cstdint>
#include <optional>
#include <string>

// Marks a request for music (to play something, or to stop) for the length of its scope, so
// replays can record it. Only the outermost request is recorded: one made while carrying out
// another, like jukebox() stopping the old music, is part of it.
//
// A request whose being made at all depends on what is actually playing (which in turn depends
// on whether the music files are present) is passed std::nullopt, so it is not recorded and
// neither is anything it does.
class MusicRequestScope
{
public:
	explicit MusicRequestScope(std::optional<std::string> request);
	~MusicRequestScope();
	MusicRequestScope(const MusicRequestScope&) = delete;
	MusicRequestScope& operator=(const MusicRequestScope&) = delete;
};

// Called with each request a MusicRequestScope records. The player points it at replay_step_music.
extern void (*music_request_recorder)(std::string request);

std::string describe_enhanced_music_request(const char* filename, int32_t track);

bool try_zcmusic(const char* filename, const char* path, int32_t track, int32_t midi, int32_t vol, int32_t fadeoutframes=0);
bool play_enh_music_crossfade(const char* name, const char* path, int32_t track, int32_t vol, int32_t fadeinframes, int32_t fadeoutframes, int32_t fademiddleframes = 0, int32_t startpos = 0, bool revertonfail = false);
