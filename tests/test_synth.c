/* Unit tests for the streaming music box synthesizer. */

#include "check.h"
#include "synth.h"

#include <stdlib.h>

static int
peak_amplitude(const int16_t *samples, size_t count)
{
	int peak = 0;
	size_t i;

	for (i = 0; i < count; i++) {
		int a = abs((int)samples[i]);
		if (a > peak)
			peak = a;
	}
	return peak;
}

static void
test_frequencies(void)
{
	/* Index 34 is A4 = 440 Hz; index 25 is middle C = 261.6256 Hz. */
	CHECK_NEAR(synth_index_frequency(34), 440.0, 1e-6);
	CHECK_NEAR(synth_index_frequency(46), 880.0, 1e-6);
	CHECK_NEAR(synth_index_frequency(25), 261.625565, 1e-4);
}

static void
test_beat_timing_and_tone(void)
{
	Synth s;
	int16_t buf[16384];
	uint8_t beat[2] = { 34, 0 };
	size_t n1, n2, tail;

	synth_init(&s, 300.0);
	synth_begin_tune(&s, 2);

	/* Two voices at 300 baud (11 bits/char) = 73.333 ms = 3234 samples. */
	n1 = synth_render_beat(&s, beat, buf, 16384);
	CHECK_EQUAL(n1, 3234);
	CHECK(peak_amplitude(buf, n1) > 2000);

	/* Rest beat drops back toward silence after the 4 ms release ramp. */
	beat[0] = 0;
	n2 = synth_render_beat(&s, beat, buf, 16384);
	CHECK_EQUAL(n2, 3234);
	CHECK(peak_amplitude(buf + 1000, n2 - 1000) < 10);

	tail = synth_end_tune(&s, buf, 16384);
	CHECK_EQUAL(tail, SYNTH_SAMPLE_RATE / 5);
}

static void
test_percussion(void)
{
	Synth s;
	int16_t buf[16384];
	uint8_t boom_beat[1] = { 1 };
	uint8_t gritch_beat[1] = { 2 };
	uint8_t rest_beat[1] = { 0 };
	size_t n;

	synth_init(&s, 300.0);
	synth_begin_tune(&s, 1);

	n = synth_render_beat(&s, boom_beat, buf, 16384);
	CHECK_EQUAL(n, 1617);
	CHECK(peak_amplitude(buf, n) > 2000);

	/* Boom should still ring into the following rest beat. */
	n = synth_render_beat(&s, rest_beat, buf, 16384);
	CHECK(peak_amplitude(buf, 1000) > 500);

	synth_begin_tune(&s, 2);
	{
		uint8_t gb[2] = { 2, 0 };
		n = synth_render_beat(&s, gb, buf, 16384);
		CHECK(peak_amplitude(buf, n) > 100);
	}
	(void)gritch_beat;
}

int
main(void)
{
	test_frequencies();
	test_beat_timing_and_tone();
	test_percussion();
	return check_result();
}
