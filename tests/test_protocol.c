/* Unit tests for the streaming music box protocol parser. */

#include "check.h"
#include "protocol.h"

#include <string.h>

typedef struct Capture {
	uint8_t term[256];
	size_t term_len;
	int starts;
	ProtocolBox last_box;
	int last_voices;
	char last_port;
	int beats;
	uint8_t beat_data[64][PROTO_MAX_VOICES];
	int ends;
	int resets;
	ProtocolBox last_reset_box;
} Capture;

static void
on_terminal(void *user, const uint8_t *data, size_t len)
{
	Capture *c = user;

	if (c->term_len + len <= sizeof c->term) {
		memcpy(c->term + c->term_len, data, len);
		c->term_len += len;
	}
}

static void
on_tune_start(void *user, ProtocolBox box, int voices, char port)
{
	Capture *c = user;

	c->starts++;
	c->last_box = box;
	c->last_voices = voices;
	c->last_port = port;
}

static void
on_beat(void *user, const uint8_t *indices, int voices)
{
	Capture *c = user;

	if (c->beats < 64)
		memcpy(c->beat_data[c->beats], indices, (size_t)voices);
	c->beats++;
}

static void
on_tune_end(void *user)
{
	Capture *c = user;

	c->ends++;
}

static void
on_reset(void *user, ProtocolBox box)
{
	Capture *c = user;

	c->resets++;
	c->last_reset_box = box;
}

static void
setup(Protocol *proto, Capture *cap, bool telnet)
{
	ProtocolCallbacks cb;

	memset(cap, 0, sizeof *cap);
	cb.user = cap;
	cb.on_terminal = on_terminal;
	cb.on_tune_start = on_tune_start;
	cb.on_beat = on_beat;
	cb.on_tune_end = on_tune_end;
	cb.on_reset = on_reset;
	protocol_init(proto, &cb, telnet);
}

static void
feed_by_one(Protocol *proto, const void *data, size_t len)
{
	const uint8_t *bytes = data;
	size_t i;

	for (i = 0; i < len; i++)
		protocol_feed(proto, &bytes[i], 1);
}

static void
test_old_box_two_voices(void)
{
	Protocol proto;
	Capture cap;
	const char stream[] = "HI" "cg     e a       9 !" "\x1F" "  b" "OK";

	setup(&proto, &cap, true);
	feed_by_one(&proto, stream, sizeof stream - 1);

	CHECK_EQUAL(cap.starts, 1);
	CHECK_EQUAL(cap.last_box, PROTO_BOX_OLD);
	CHECK_EQUAL(cap.last_voices, 2);
	CHECK_EQUAL(cap.beats, 2);
	CHECK_EQUAL(cap.beat_data[0][0], '9' - 32);
	CHECK_EQUAL(cap.beat_data[0][1], ' ' - 32);
	CHECK_EQUAL(cap.beat_data[1][0], '!' - 32);
	CHECK_EQUAL(cap.beat_data[1][1], ' ' - 32);
	CHECK_EQUAL(cap.ends, 1);
	CHECK_EQUAL(cap.term_len, 4);
	CHECK_EQUAL(memcmp(cap.term, "HIOK", 4), 0);
}

static void
test_new_box_four_voices(void)
{
	Protocol proto;
	Capture cap;
	const char stream[] = "A" "\x11" "O#0    #0" "9   " "!\"  " "\x11" " " "B";

	setup(&proto, &cap, true);
	feed_by_one(&proto, stream, sizeof stream - 1);

	CHECK_EQUAL(cap.starts, 1);
	CHECK_EQUAL(cap.last_box, PROTO_BOX_NEW);
	CHECK_EQUAL(cap.last_voices, 4);
	CHECK_EQUAL(cap.last_port, 'O');
	CHECK_EQUAL(cap.beats, 2);
	CHECK_EQUAL(cap.beat_data[0][0], '9' - 32);
	CHECK_EQUAL(cap.beat_data[0][1], 0);
	CHECK_EQUAL(cap.beat_data[1][0], 1);
	CHECK_EQUAL(cap.beat_data[1][1], 2);
	CHECK_EQUAL(cap.ends, 1);
	CHECK_EQUAL(cap.term_len, 2);
	CHECK_EQUAL(memcmp(cap.term, "AB", 2), 0);
}

static void
test_resets(void)
{
	Protocol proto;
	Capture cap;
	const char old_reset[] = "X" "cg     G A       B" "Y";
	const char new_reset[] = "P" "\x11" " " "Q";

	setup(&proto, &cap, true);
	protocol_feed(&proto, (const uint8_t *)old_reset, sizeof old_reset - 1);
	CHECK_EQUAL(cap.resets, 1);
	CHECK_EQUAL(cap.last_reset_box, PROTO_BOX_OLD);
	CHECK_EQUAL(cap.term_len, 2);
	CHECK_EQUAL(memcmp(cap.term, "XY", 2), 0);

	setup(&proto, &cap, true);
	protocol_feed(&proto, (const uint8_t *)new_reset, sizeof new_reset - 1);
	CHECK_EQUAL(cap.resets, 1);
	CHECK_EQUAL(cap.last_reset_box, PROTO_BOX_NEW);
	CHECK_EQUAL(cap.term_len, 2);
	CHECK_EQUAL(memcmp(cap.term, "PQ", 2), 0);
}

static void
test_false_prefix_recovery(void)
{
	Protocol proto;
	Capture cap;
	const char text[] = "cat cg  hello cg     d x";

	setup(&proto, &cap, true);
	feed_by_one(&proto, text, sizeof text - 1);
	protocol_flush(&proto);

	CHECK_EQUAL(cap.starts, 0);
	CHECK_EQUAL(cap.term_len, sizeof text - 1);
	CHECK_EQUAL(memcmp(cap.term, text, sizeof text - 1), 0);
}

static void
test_telnet_iac_interleaving(void)
{
	Protocol proto;
	Capture cap;
	/* IAC WILL ECHO interleaved inside an old-box header and tune. */
	const uint8_t stream[] = {
		'c', 'g', ' ', ' ', ' ', ' ', ' ', 'd',
		255, 251, 1,
		' ', 'a', ' ', ' ', ' ', ' ', ' ', ' ', ' ',
		'9',
		255, 253, 3,
		'b'
	};

	setup(&proto, &cap, true);
	feed_by_one(&proto, stream, sizeof stream);

	CHECK_EQUAL(cap.starts, 1);
	CHECK_EQUAL(cap.last_voices, 1);
	CHECK_EQUAL(cap.beats, 1);
	CHECK_EQUAL(cap.beat_data[0][0], '9' - 32);
	CHECK_EQUAL(cap.ends, 1);
	CHECK_EQUAL(cap.term_len, 6);
	CHECK_EQUAL(cap.term[0], 255);
	CHECK_EQUAL(cap.term[1], 251);
	CHECK_EQUAL(cap.term[2], 1);
	CHECK_EQUAL(cap.term[3], 255);
	CHECK_EQUAL(cap.term[4], 253);
	CHECK_EQUAL(cap.term[5], 3);
}

static void
test_clogo_old_box(void)
{
	Protocol proto;
	Capture cap;
	/* CLOGO (RJL; MUSOPS 21) sends notes immediately after " a" with no
	 * 7-space LLOGO padding. */
	const char direct[] = "HI" "cg     e a9 ! b" "OK";
	/* Leading rests (< 7 spaces) in CLOGO must be preserved. */
	const char leading_rest[] = "cg     e a 9! b";

	setup(&proto, &cap, true);
	feed_by_one(&proto, direct, sizeof direct - 1);

	CHECK_EQUAL(cap.starts, 1);
	CHECK_EQUAL(cap.last_box, PROTO_BOX_OLD);
	CHECK_EQUAL(cap.last_voices, 2);
	CHECK_EQUAL(cap.beats, 2);
	CHECK_EQUAL(cap.beat_data[0][0], '9' - 32);
	CHECK_EQUAL(cap.beat_data[0][1], ' ' - 32);
	CHECK_EQUAL(cap.beat_data[1][0], '!' - 32);
	CHECK_EQUAL(cap.beat_data[1][1], ' ' - 32);
	CHECK_EQUAL(cap.ends, 1);
	CHECK_EQUAL(cap.term_len, 4);
	CHECK_EQUAL(memcmp(cap.term, "HIOK", 4), 0);

	setup(&proto, &cap, true);
	feed_by_one(&proto, leading_rest, sizeof leading_rest - 1);

	CHECK_EQUAL(cap.starts, 1);
	CHECK_EQUAL(cap.last_box, PROTO_BOX_OLD);
	CHECK_EQUAL(cap.last_voices, 2);
	CHECK_EQUAL(cap.beats, 2);
	CHECK_EQUAL(cap.beat_data[0][0], 0);
	CHECK_EQUAL(cap.beat_data[0][1], '9' - 32);
	CHECK_EQUAL(cap.beat_data[1][0], '!' - 32);
	CHECK_EQUAL(cap.beat_data[1][1], 0);
	CHECK_EQUAL(cap.ends, 1);
}

static void
test_bbn_logo_new_box(void)
{
	Protocol proto;
	Capture cap;
	/* BBN Logo (BBN; LOGO MAC, MBNEW) sends ^Q J #<ctrl> without LLOGO's
	 * "#0    " flush prefix, supports 3 voices ('1'), and ends with "#@". */
	const char three_voice[] = "A" "\x11" "J#1" "9  " "!\" " "#@" "\x11" " " "B";
	const char four_voice_direct[] = "\x11" "J#0" "9   " "!\"  " "#@" "\x11" " ";
	const char four_voice_rest[] = "\x11" "J#0" "    " "9   " "#@" "\x11" " ";
	const char four_voice_silent_only[] = "\x11" "J#0" "    " "#@" "\x11" " ";

	setup(&proto, &cap, true);
	feed_by_one(&proto, three_voice, sizeof three_voice - 1);

	CHECK_EQUAL(cap.starts, 1);
	CHECK_EQUAL(cap.last_box, PROTO_BOX_NEW);
	CHECK_EQUAL(cap.last_voices, 3);
	CHECK_EQUAL(cap.last_port, 'J');
	CHECK_EQUAL(cap.beats, 2);
	CHECK_EQUAL(cap.beat_data[0][0], '9' - 32);
	CHECK_EQUAL(cap.beat_data[0][1], 0);
	CHECK_EQUAL(cap.beat_data[0][2], 0);
	CHECK_EQUAL(cap.beat_data[1][0], 1);
	CHECK_EQUAL(cap.beat_data[1][1], 2);
	CHECK_EQUAL(cap.beat_data[1][2], 0);
	CHECK_EQUAL(cap.ends, 1);
	CHECK_EQUAL(cap.term_len, 2);
	CHECK_EQUAL(memcmp(cap.term, "AB", 2), 0);

	setup(&proto, &cap, true);
	feed_by_one(&proto, four_voice_direct, sizeof four_voice_direct - 1);

	CHECK_EQUAL(cap.starts, 1);
	CHECK_EQUAL(cap.last_box, PROTO_BOX_NEW);
	CHECK_EQUAL(cap.last_voices, 4);
	CHECK_EQUAL(cap.last_port, 'J');
	CHECK_EQUAL(cap.beats, 2);
	CHECK_EQUAL(cap.beat_data[0][0], '9' - 32);
	CHECK_EQUAL(cap.beat_data[1][0], 1);
	CHECK_EQUAL(cap.beat_data[1][1], 2);
	CHECK_EQUAL(cap.ends, 1);

	setup(&proto, &cap, true);
	feed_by_one(&proto, four_voice_rest, sizeof four_voice_rest - 1);

	CHECK_EQUAL(cap.starts, 1);
	CHECK_EQUAL(cap.last_voices, 4);
	CHECK_EQUAL(cap.beats, 2);
	CHECK_EQUAL(cap.beat_data[0][0], 0);
	CHECK_EQUAL(cap.beat_data[1][0], '9' - 32);
	CHECK_EQUAL(cap.ends, 1);

	setup(&proto, &cap, true);
	feed_by_one(&proto, four_voice_silent_only, sizeof four_voice_silent_only - 1);

	CHECK_EQUAL(cap.starts, 1);
	CHECK_EQUAL(cap.last_voices, 4);
	CHECK_EQUAL(cap.beats, 1);
	CHECK_EQUAL(cap.beat_data[0][0], 0);
	CHECK_EQUAL(cap.ends, 1);
}

int
main(void)
{
	test_old_box_two_voices();
	test_clogo_old_box();
	test_new_box_four_voices();
	test_bbn_logo_new_box();
	test_resets();
	test_false_prefix_recovery();
	test_telnet_iac_interleaving();
	return check_result();
}
