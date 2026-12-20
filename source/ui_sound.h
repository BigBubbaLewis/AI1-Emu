// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Library sounds: short menu sounds made in code (no sound files, so nothing to license)
// and optional background music from the player's own files: every .mp3 and .wav in
// themes/music/, shuffled and played one after another (or themes/music.wav, looped),
// quietly. Both are off until switched on (menu sounds in Settings > Sound, music on the Music tab),
// and both stop while a game runs (the game has the audio device to itself on Switch).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace uisound {
enum Effect { Move, Select, Back, Toggle };
// volume: 0 low, 1 medium, 2 high. Opens or closes the audio device as needed.
// Songs were added or removed: the next configure() reads the music folder again.
void rescanMusic();
void configure(bool effects, int effectVolume, bool music, int musicVolume, const std::string& musicFile);
void play(Effect e);
// Pauses everything (a game is starting) or resumes it (back in the library).
void suspend(bool paused);
void shutdown();
// "" when the music file plays (or music is off); otherwise why it does not.
std::string musicProblem();

// Music in games: the same music, but with no audio device of its own. The game's runner
// mixes it into the game's sound (mixInto), so it works wherever the game's sound does,
// Switch included. startInGame returns false when there is no music to play.
bool startInGame(int musicVolume, const std::string& musicFile);
void stopInGame();
// Adds the music to stereo 16-bit game sound at `rate` Hz, scaled by gain (0..1).
void mixInto(int16_t* stereo, size_t frames, unsigned rate, float gain);
// Next (+1) or previous (-1) song, and the name of the song playing ("" when none).
void skipSong(int direction);
std::string nowPlaying();
// The Music tab: pause and resume the music (kept until resumed; a game starting and ending
// doesn't undo it), the songs in the music folder by name (sorted, as playSong counts them),
// and playing one of them now. playSong does nothing while no music is playing.
void setMusicPaused(bool pause);
bool musicPaused();
std::vector<std::string> songNames(const std::string& musicFile);
void playSong(const std::string& musicFile, size_t index);
}
