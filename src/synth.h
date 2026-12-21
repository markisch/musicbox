/* Streaming sound synthesizer for the MIT Logo music box.
 *
 * The model follows measurements of a 1971 TV recording of Marvin Minsky's
 * box, ported from LLOGO's Common Lisp musicbox.lisp to beat-by-beat C99.
 * See doc/hardware.md for which parameters come from evidence and which are
 * our model. */

#ifndef SYNTH_H
#define SYNTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	SYNTH_SAMPLE_RATE = 44100,
	SYNTH_MAX_VOICES = 4,
	SYNTH_BOOM_SAMPLES = SYNTH_SAMPLE_RATE / 4,
	SYNTH_GRITCH_MAX = SYNTH_SAMPLE_RATE,
	SYNTH_MAX_HITS = 32
};

typedef struct SynthVoice {
	double phase;
	double step;
	double level;
	bool tone;
} SynthVoice;

typedef struct SynthHit {
	bool active;
	bool is_gritch;
	size_t pos;
} SynthHit;

typedef struct Synth {
	double baud;
	int voices;
	double beat_length;
	size_t beat_count;
	size_t sample_pos;
	SynthVoice voice[SYNTH_MAX_VOICES];
	SynthHit hits[SYNTH_MAX_HITS];
	double low;
	double low_alpha;
	double boom[SYNTH_BOOM_SAMPLES];
	double gritch[SYNTH_GRITCH_MAX];
	size_t gritch_len;
	uint32_t new_assumptions;
} Synth;

/* Initialize synthesizer state and precompute the boom waveform.
 * baud is the serial line speed in bits/sec (300 for the original box). */
void synth_init(Synth *s, double baud);

/* Start a new tune with the given number of voices (1..4). */
void synth_begin_tune(Synth *s, int voices);

/* Render one beat of indices (each 0..63) into out (capacity max_samples).
 * Returns the number of 16-bit mono samples written. */
size_t synth_render_beat(Synth *s, const uint8_t *indices,
                         int16_t *out, size_t max_samples);

/* Render the release tail (0.2 s) at the end of a tune.
 * Returns the number of samples written. */
size_t synth_end_tune(Synth *s, int16_t *out, size_t max_samples);

/* Silence all voices and ringing percussion immediately (on reset). */
void synth_reset(Synth *s);

/* Frequency in Hz for a pitch index (4..63; 25 = middle C, 34 = A4 440 Hz). */
double synth_index_frequency(int index);

#endif
