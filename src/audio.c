/* SDL2 audio queue output and WAV writer, see audio.h. */

#include "audio.h"
#include "synth.h"

#include <SDL.h>
#include <stdio.h>
#include <string.h>

static void
put_u16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)(v & 0xFF);
	p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static void
put_u32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v & 0xFF);
	p[1] = (uint8_t)((v >> 8) & 0xFF);
	p[2] = (uint8_t)((v >> 16) & 0xFF);
	p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static bool
write_wav_header(FILE *f, uint32_t sample_count)
{
	uint8_t hdr[44];
	uint32_t data_bytes = sample_count * 2u;

	memcpy(hdr + 0, "RIFF", 4);
	put_u32(hdr + 4, 36u + data_bytes);
	memcpy(hdr + 8, "WAVEfmt ", 8);
	put_u32(hdr + 16, 16u);
	put_u16(hdr + 20, 1u);
	put_u16(hdr + 22, 1u);
	put_u32(hdr + 24, (uint32_t)SYNTH_SAMPLE_RATE);
	put_u32(hdr + 28, (uint32_t)SYNTH_SAMPLE_RATE * 2u);
	put_u16(hdr + 32, 2u);
	put_u16(hdr + 34, 16u);
	memcpy(hdr + 36, "data", 4);
	put_u32(hdr + 40, data_bytes);
	return fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr;
}

bool
audio_open(Audio *audio, bool enable_audio, const char *wav_path,
           char *err, size_t err_size)
{
	memset(audio, 0, sizeof *audio);

	if (wav_path != NULL) {
		audio->wav = fopen(wav_path, "wb");
		if (audio->wav == NULL) {
			snprintf(err, err_size, "cannot open WAV file %s", wav_path);
			return false;
		}
		if (!write_wav_header(audio->wav, 0)) {
			snprintf(err, err_size, "cannot write WAV header to %s", wav_path);
			fclose(audio->wav);
			audio->wav = NULL;
			return false;
		}
	}

	if (enable_audio) {
		SDL_AudioSpec want;

		if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
			snprintf(err, err_size, "SDL_InitSubSystem failed (%s)", SDL_GetError());
			audio_close(audio);
			return false;
		}
		audio->sdl_ready = true;
		memset(&want, 0, sizeof want);
		want.freq = SYNTH_SAMPLE_RATE;
		want.format = AUDIO_S16LSB;
		want.channels = 1;
		want.samples = 2048;
		audio->device = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
		if (audio->device == 0) {
			snprintf(err, err_size, "SDL_OpenAudioDevice failed (%s)", SDL_GetError());
			audio_close(audio);
			return false;
		}
		SDL_PauseAudioDevice(audio->device, 0);
		audio->enabled = true;
	}

	return true;
}

void
audio_write(Audio *audio, const int16_t *samples, size_t count)
{
	if (count == 0)
		return;
	if (audio->enabled)
		SDL_QueueAudio(audio->device, samples, (Uint32)(count * sizeof(int16_t)));
	if (audio->wav != NULL) {
		size_t i;

		for (i = 0; i < count; i++) {
			uint8_t le[2];
			put_u16(le, (uint16_t)samples[i]);
			if (fwrite(le, 1, 2, audio->wav) == 2)
				audio->wav_samples++;
		}
	}
}

void
audio_clear(Audio *audio)
{
	if (audio->enabled)
		SDL_ClearQueuedAudio(audio->device);
}

void
audio_drain(Audio *audio)
{
	if (!audio->enabled)
		return;
	while (SDL_GetQueuedAudioSize(audio->device) > 0)
		SDL_Delay(10);
}

void
audio_close(Audio *audio)
{
	if (audio->wav != NULL) {
		if (fseek(audio->wav, 0, SEEK_SET) == 0)
			write_wav_header(audio->wav, audio->wav_samples);
		fclose(audio->wav);
		audio->wav = NULL;
	}
	if (audio->enabled) {
		SDL_CloseAudioDevice(audio->device);
		audio->device = 0;
		audio->enabled = false;
	}
	if (audio->sdl_ready) {
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
		audio->sdl_ready = false;
	}
}
