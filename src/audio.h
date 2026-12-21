/* SDL2 audio queue output and optional 16-bit mono WAV recording. */

#ifndef AUDIO_H
#define AUDIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct Audio {
	unsigned int device;
	bool sdl_ready;
	bool enabled;
	FILE *wav;
	uint32_t wav_samples;
} Audio;

/* Open SDL2 audio (if enable_audio is true) and/or a WAV file (if wav_path is
 * non-NULL).  Returns false only if a requested output could not be opened,
 * writing a short message to err. */
bool audio_open(Audio *audio, bool enable_audio, const char *wav_path,
                char *err, size_t err_size);

/* Queue 16-bit mono samples for playback and append them to the WAV file. */
void audio_write(Audio *audio, const int16_t *samples, size_t count);

/* Drop any queued audio immediately (used on music box reset). */
void audio_clear(Audio *audio);

/* Block until all queued SDL2 audio has finished playing. */
void audio_drain(Audio *audio);

/* Finalize WAV header and close SDL2 audio. */
void audio_close(Audio *audio);

#endif
