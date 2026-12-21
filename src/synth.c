/* Streaming sound synthesizer for the MIT Logo music box, see synth.h. */

#include "synth.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static void
note_assumption(Synth *s, int number)
{
	if (number >= 1 && number < 32)
		s->new_assumptions |= (uint32_t)1 << number;
}

double
synth_index_frequency(int index)
{
	return 440.0 * pow(2.0, (double)(index - 34) / 12.0);
}

/* PolyBLEP correction near a square-wave transition at phase 0. */
static double
smooth_jump(double phase, double step)
{
	if (phase < step) {
		double x = phase / step;
		return x + x - x * x - 1.0;
	}
	if (phase > 1.0 - step) {
		double x = (phase - 1.0) / step;
		return x * x + x + x + 1.0;
	}
	return 0.0;
}

static void
build_boom(double *boom)
{
	static const struct {
		double hz;
		double level;
	} partials[] = {
		{ 219.0, 0.32 }, { 291.0, 1.00 }, { 359.0, 0.15 }, { 435.0, 0.11 },
		{ 505.0, 0.36 }, { 576.0, 0.16 }, { 709.0, 0.20 }, { 781.0, 0.15 }
	};
	size_t i, p;

	for (i = 0; i < SYNTH_BOOM_SAMPLES; i++) {
		double t = (double)i / (double)SYNTH_SAMPLE_RATE;
		double attack = t / 0.006;
		double env, sum = 0.0;

		if (attack > 1.0)
			attack = 1.0;
		if (t < 0.045)
			env = 1.0;
		else
			env = 0.75 * exp((0.045 - t) / 0.007)
			      + 0.25 * exp((0.045 - t) / 0.030);
		for (p = 0; p < sizeof partials / sizeof partials[0]; p++)
			sum += partials[p].level * sin(2.0 * M_PI * partials[p].hz * t);
		boom[i] = 0.42 * attack * env * sum;
	}
}

/* Deterministic PRNG so gritch sounds identical every time, as on the box. */
static double
next_noise(uint32_t *state)
{
	uint32_t x = *state;

	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	*state = x;
	return ((double)x / 2147483647.5) - 1.0;
}

static void
build_gritch(Synth *s)
{
	double length = s->beat_length / (double)SYNTH_SAMPLE_RATE;
	double clamped_len = length < 0.15 ? length : 0.15;
	double on = clamped_len - 0.023;
	double w = 2.0 * M_PI * 650.0 / (double)SYNTH_SAMPLE_RATE;
	double q = 0.985;
	double two_q_cos = 2.0 * q * cos(w);
	double q_sq = q * q;
	double y1 = 0.0, y2 = 0.0, fast = 0.0, slow = 0.0;
	uint32_t rng = 1971u;
	size_t n = (size_t)floor(s->beat_length + (double)SYNTH_SAMPLE_RATE / 10.0);
	size_t i;

	if (on < 0.02)
		on = 0.02;
	if (n > SYNTH_GRITCH_MAX)
		n = SYNTH_GRITCH_MAX;
	s->gritch_len = n;

	for (i = 0; i < n; i++) {
		double t = (double)i / (double)SYNTH_SAMPLE_RATE;
		double x = next_noise(&rng);
		double y = x + two_q_cos * y1 - q_sq * y2;
		double attack = t / 0.01;
		double env;

		y2 = y1;
		y1 = y;
		fast += 0.25 * (x - fast);
		slow += 0.05 * (fast - slow);
		if (attack > 1.0)
			attack = 1.0;
		env = (t < on) ? 1.0 : exp((on - t) / 0.014);
		s->gritch[i] = attack * env * (0.0052 * y + 0.022 * (fast - slow));
	}
}

static void
trigger_hit(Synth *s, bool is_gritch)
{
	size_t i;

	for (i = 0; i < SYNTH_MAX_HITS; i++) {
		if (!s->hits[i].active) {
			s->hits[i].active = true;
			s->hits[i].is_gritch = is_gritch;
			s->hits[i].pos = 0;
			return;
		}
	}
}

static size_t
render_samples(Synth *s, size_t count, int16_t *out, size_t max_samples)
{
	const double ramp = 1.0 / (0.004 * (double)SYNTH_SAMPLE_RATE);
	size_t i;
	int v;

	if (count > max_samples)
		count = max_samples;

	for (i = 0; i < count; i++) {
		double sample = 0.0;
		size_t h;

		for (v = 0; v < s->voices; v++) {
			SynthVoice *voice = &s->voice[v];

			if (voice->tone) {
				voice->level += ramp;
				if (voice->level > 1.0)
					voice->level = 1.0;
			} else {
				voice->level -= ramp;
				if (voice->level < 0.0)
					voice->level = 0.0;
			}
			if (voice->level > 0.0) {
				double other, sq;

				voice->phase += voice->step;
				if (voice->phase >= 1.0)
					voice->phase -= 1.0;
				other = (voice->phase < 0.5) ? (voice->phase + 0.5)
				                             : (voice->phase - 0.5);
				sq = (voice->phase < 0.5 ? 1.0 : -1.0)
				     + smooth_jump(voice->phase, voice->step)
				     - smooth_jump(other, voice->step);
				sample += 0.16 * voice->level * sq;
			}
		}

		for (h = 0; h < SYNTH_MAX_HITS; h++) {
			if (!s->hits[h].active)
				continue;
			if (s->hits[h].is_gritch) {
				if (s->hits[h].pos < s->gritch_len) {
					sample += s->gritch[s->hits[h].pos++];
				} else {
					s->hits[h].active = false;
				}
			} else {
				if (s->hits[h].pos < SYNTH_BOOM_SAMPLES) {
					sample += s->boom[s->hits[h].pos++];
				} else {
					s->hits[h].active = false;
				}
			}
		}

		/* Single-pole 4000 Hz low-pass modeling the small speaker. */
		s->low += s->low_alpha * (sample - s->low);
		{
			double scaled = 0.65 * s->low;

			if (scaled > 1.0)
				scaled = 1.0;
			else if (scaled < -1.0)
				scaled = -1.0;
			out[i] = (int16_t)llround(32000.0 * scaled);
		}
	}
	return count;
}

void
synth_init(Synth *s, double baud)
{
	memset(s, 0, sizeof *s);
	s->baud = (baud > 0.0) ? baud : 300.0;
	s->low_alpha = 1.0 - exp(-2.0 * M_PI * 4000.0 / (double)SYNTH_SAMPLE_RATE);
	build_boom(s->boom);
}

void
synth_reset(Synth *s)
{
	memset(s->voice, 0, sizeof s->voice);
	memset(s->hits, 0, sizeof s->hits);
	s->low = 0.0;
	s->beat_count = 0;
	s->sample_pos = 0;
}

void
synth_begin_tune(Synth *s, int voices)
{
	if (voices < 1)
		voices = 1;
	if (voices > SYNTH_MAX_VOICES)
		voices = SYNTH_MAX_VOICES;
	synth_reset(s);
	s->voices = voices;
	s->beat_length = (double)SYNTH_SAMPLE_RATE * (double)voices / (s->baud / 11.0);
	build_gritch(s);
}

size_t
synth_render_beat(Synth *s, const uint8_t *indices,
                  int16_t *out, size_t max_samples)
{
	size_t next_pos, count;
	int v;

	for (v = 0; v < s->voices; v++) {
		int idx = indices[v];

		if (idx >= 4) {
			s->voice[v].tone = true;
			s->voice[v].step = synth_index_frequency(idx) / (double)SYNTH_SAMPLE_RATE;
		} else {
			s->voice[v].tone = false;
			if (idx == 1) {
				note_assumption(s, 6);
				trigger_hit(s, false);
			} else if (idx == 2) {
				note_assumption(s, 7);
				trigger_hit(s, true);
			}
		}
	}

	s->beat_count++;
	next_pos = (size_t)floor((double)s->beat_count * s->beat_length);
	count = (next_pos > s->sample_pos) ? (next_pos - s->sample_pos) : 0;
	s->sample_pos = next_pos;
	return render_samples(s, count, out, max_samples);
}

size_t
synth_end_tune(Synth *s, int16_t *out, size_t max_samples)
{
	int v;

	for (v = 0; v < s->voices; v++)
		s->voice[v].tone = false;
	return render_samples(s, SYNTH_SAMPLE_RATE / 5, out, max_samples);
}
