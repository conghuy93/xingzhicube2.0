/*
 * Background MP3 Player - C interface
 * Plays audio files silently (no UI) from SD card.
 * Intended for: dance.mp3, 1.mp3, 2.mp3, 3.mp3, 4.mp3
 * Use from C or C++ files.
 */
#ifndef BG_PLAYER_C_H
#define BG_PLAYER_C_H

#ifdef __cplusplus
class AudioCodec;
extern "C" {
// Initialize the background player. Call once after SD card is mounted.
void BgPlayer_Init(AudioCodec* codec);
#endif

// Play a file from SD card (e.g. "/sdcard/dance.mp3", "/sdcard/1.mp3").
// Non-blocking – returns immediately; playback runs on a background task.
// Calling while already playing stops the current track first.
void BgPlayer_Play(const char* filepath);

// Stop current playback.
void BgPlayer_Stop(void);

// Returns 1 if currently playing, 0 otherwise.
int BgPlayer_IsPlaying(void);

#ifdef __cplusplus
}
#endif

#endif // BG_PLAYER_C_H
