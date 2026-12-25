/* Streaming parser for the MIT Logo music box serial protocols, see protocol.h.
 *
 * Frame formats come from LLOGO; MUSIC 13/14 (PLYTUN, OLDMUSIC, NEWMUSIC),
 * CLOGO (RJL; MUSOPS 21, MBOUT), and BBN Logo (BBN; LOGO MAC, MBNEW).
 *   Old (Minsky) box tune:
 *     "cg     " + ('d'..'g' for 1..4 voices) + " a" + [7 spaces (LLOGO)] + notes + 'b'
 *   Old box reset:
 *     "cg     G A       B"
 *   New (Thornton) box tune:
 *     0x11 + ('O'|'J'|'E') + ["#0    "] + '#' + ('S'->1, '"'->2, '1'->3, '0'->4)
 *       + notes + ["#@" (BBN Logo)] + 0x11 ' '
 *   New box reset:
 *     0x11 ' '
 */

#include "protocol.h"

#include <string.h>

enum {
	ASCII_DC1 = 0x11,
	ASCII_US = 0x1F,
	TELNET_CMD_SE = 240,
	TELNET_CMD_SB = 250,
	TELNET_CMD_WILL = 251,
	TELNET_CMD_WONT = 252,
	TELNET_CMD_DO = 253,
	TELNET_CMD_DONT = 254,
	TELNET_CMD_IAC = 255
};

static const char old_head[] = "cg     ";
static const char old_tail[] = " a";
static const char old_reset_tail[] = " A       B";

enum {
	OLD_LLOGO_PAD_SPACES = 7
};

static void
note_assumption(Protocol *proto, int number)
{
	if (number >= 1 && number < 32)
		proto->new_assumptions |= (uint32_t)1 << number;
}

static int
decode_new_box_voices(Protocol *proto, uint8_t b)
{
	if (b == (uint8_t)'S')
		return 1;
	if (b == (uint8_t)'"')
		return 2;
	if (b == (uint8_t)'1')
		return 3;
	if (b == (uint8_t)'0')
		return 4;
	/* Assumption 3: unknown voice selector defaults to 4 voices,
	 * matching the fallback branch in MUSIC 13. */
	note_assumption(proto, 3);
	return 4;
}

static void
emit_terminal(Protocol *proto, const uint8_t *data, size_t len)
{
	if (len > 0 && proto->cb.on_terminal != NULL)
		proto->cb.on_terminal(proto->cb.user, data, len);
}

static void
emit_terminal_byte(Protocol *proto, uint8_t b)
{
	emit_terminal(proto, &b, 1);
}

static void
flush_prefix(Protocol *proto)
{
	if (proto->prefix_len > 0) {
		note_assumption(proto, 4);
		emit_terminal(proto, proto->prefix, proto->prefix_len);
		proto->prefix_len = 0;
	}
	proto->state = PROTO_PASS;
}

static void
start_tune(Protocol *proto, ProtocolBox box, int voices, char port)
{
	proto->active_box = box;
	proto->voices = voices;
	proto->port = port;
	proto->beat_len = 0;
	proto->prefix_len = 0;
	proto->state = (box == PROTO_BOX_OLD) ? PROTO_PLAY_OLD : PROTO_PLAY_NEW;
	if (proto->cb.on_tune_start != NULL)
		proto->cb.on_tune_start(proto->cb.user, box, voices, port);
}

static void
end_tune(Protocol *proto)
{
	proto->state = PROTO_PASS;
	proto->active_box = PROTO_BOX_NONE;
	proto->beat_len = 0;
	if (proto->cb.on_tune_end != NULL)
		proto->cb.on_tune_end(proto->cb.user);
}

static void
push_note_byte(Protocol *proto, uint8_t b)
{
	if (b == ASCII_US || b == 0) {
		/* Assumption 1: 0x1F (octal 37, documented in MUSIC 13) and NUL are
		 * ignored inside a tune. */
		note_assumption(proto, 1);
		return;
	}
	if (b >= 32 && b <= 95) {
		uint8_t idx = (uint8_t)(b - 32);

		if (idx == 3)
			note_assumption(proto, 2);
		proto->beat[proto->beat_len++] = idx;
		if (proto->beat_len >= proto->voices) {
			if (proto->cb.on_beat != NULL)
				proto->cb.on_beat(proto->cb.user, proto->beat, proto->voices);
			proto->beat_len = 0;
		}
		return;
	}
	/* Assumption 5: unexpected bytes mid-tune are ignored. */
	note_assumption(proto, 5);
}

static void
feed_data_byte(Protocol *proto, uint8_t b)
{
	switch (proto->state) {
	case PROTO_PASS:
		if (b == (uint8_t)'c') {
			proto->prefix[0] = b;
			proto->prefix_len = 1;
			proto->old_is_reset = false;
			proto->state = PROTO_MATCH_OLD;
		} else if (b == ASCII_DC1) {
			proto->prefix[0] = b;
			proto->prefix_len = 1;
			proto->state = PROTO_MATCH_NEW;
		} else {
			emit_terminal_byte(proto, b);
		}
		return;

	case PROTO_MATCH_OLD:
		if (proto->prefix_len < 7) {
			if (b == (uint8_t)old_head[proto->prefix_len]) {
				proto->prefix[proto->prefix_len++] = b;
				return;
			}
			flush_prefix(proto);
			feed_data_byte(proto, b);
			return;
		}
		if (proto->prefix_len == 7) {
			if (b >= (uint8_t)'d' && b <= (uint8_t)'g') {
				proto->voices = (int)(b - (uint8_t)'c');
				proto->old_is_reset = false;
				proto->prefix[proto->prefix_len++] = b;
				return;
			}
			if (b == (uint8_t)'G') {
				proto->old_is_reset = true;
				proto->prefix[proto->prefix_len++] = b;
				return;
			}
			flush_prefix(proto);
			feed_data_byte(proto, b);
			return;
		}
		if (proto->old_is_reset) {
			size_t idx = proto->prefix_len - 8;

			if (b == (uint8_t)old_reset_tail[idx]) {
				proto->prefix[proto->prefix_len++] = b;
				if (proto->prefix_len == 18) {
					proto->prefix_len = 0;
					proto->state = PROTO_PASS;
					if (proto->cb.on_reset != NULL)
						proto->cb.on_reset(proto->cb.user, PROTO_BOX_OLD);
				}
				return;
			}
			flush_prefix(proto);
			feed_data_byte(proto, b);
			return;
		} else {
			size_t idx = proto->prefix_len - 8;

			if (b == (uint8_t)old_tail[idx]) {
				proto->prefix[proto->prefix_len++] = b;
				if (proto->prefix_len == 10) {
					start_tune(proto, PROTO_BOX_OLD, proto->voices, 0);
					proto->old_pad_spaces = 0;
					proto->state = PROTO_OLD_PAD;
				}
				return;
			}
			flush_prefix(proto);
			feed_data_byte(proto, b);
			return;
		}

	case PROTO_OLD_PAD:
		/* LLOGO sends 7 spaces after " a", while CLOGO (RJL; MUSOPS 21) sends
		 * notes immediately.  Consume 7 leading spaces as LLOGO padding; if a
		 * non-space arrives sooner, replay any buffered spaces as rest notes. */
		if (b == (uint8_t)' ') {
			proto->old_pad_spaces++;
			if (proto->old_pad_spaces == OLD_LLOGO_PAD_SPACES) {
				proto->old_pad_spaces = 0;
				proto->state = PROTO_PLAY_OLD;
			}
			return;
		}
		{
			int i;

			proto->state = PROTO_PLAY_OLD;
			for (i = 0; i < proto->old_pad_spaces; i++)
				push_note_byte(proto, (uint8_t)' ');
			proto->old_pad_spaces = 0;
		}
		if (b == (uint8_t)'b') {
			end_tune(proto);
			return;
		}
		push_note_byte(proto, b);
		return;

	case PROTO_MATCH_NEW:
		if (proto->prefix_len == 1) {
			if (b == (uint8_t)' ') {
				proto->prefix_len = 0;
				proto->state = PROTO_PASS;
				if (proto->cb.on_reset != NULL)
					proto->cb.on_reset(proto->cb.user, PROTO_BOX_NEW);
				return;
			}
			if (b == (uint8_t)'O' || b == (uint8_t)'J' || b == (uint8_t)'E') {
				proto->port = (char)b;
				proto->prefix[proto->prefix_len++] = b;
				return;
			}
			flush_prefix(proto);
			feed_data_byte(proto, b);
			return;
		}
		if (proto->prefix_len == 2) {
			if (b == (uint8_t)'#') {
				proto->prefix[proto->prefix_len++] = b;
				return;
			}
			flush_prefix(proto);
			feed_data_byte(proto, b);
			return;
		}
		if (proto->prefix_len == 3) {
			if (b == (uint8_t)'0') {
				/* Could be LLOGO's "#0    #<ctrl>" flush prefix or
				 * BBN Logo's 4-voice "#0<notes>". */
				proto->prefix[proto->prefix_len++] = b;
				return;
			}
			start_tune(proto, PROTO_BOX_NEW,
			           decode_new_box_voices(proto, b), proto->port);
			return;
		}
		if (proto->prefix_len < 8) {
			if (b == (uint8_t)' ') {
				proto->prefix[proto->prefix_len++] = b;
				return;
			}
			{
				size_t spaces = proto->prefix_len - 4;
				size_t i;

				start_tune(proto, PROTO_BOX_NEW, 4, proto->port);
				for (i = 0; i < spaces; i++)
					push_note_byte(proto, (uint8_t)' ');
			}
			feed_data_byte(proto, b);
			return;
		}
		if (proto->prefix_len == 8) {
			if (b == (uint8_t)'#') {
				proto->prefix[proto->prefix_len++] = b;
				return;
			}
			{
				int i;

				start_tune(proto, PROTO_BOX_NEW, 4, proto->port);
				for (i = 0; i < 4; i++)
					push_note_byte(proto, (uint8_t)' ');
			}
			feed_data_byte(proto, b);
			return;
		}
		if (proto->prefix_len == 9) {
			if (b == (uint8_t)'@') {
				/* BBN Logo 4-voice silent beat followed by "#@" silence. */
				int i;

				start_tune(proto, PROTO_BOX_NEW, 4, proto->port);
				for (i = 0; i < 4; i++)
					push_note_byte(proto, (uint8_t)' ');
				proto->beat_len = 0;
				return;
			}
			start_tune(proto, PROTO_BOX_NEW,
			           decode_new_box_voices(proto, b), proto->port);
			return;
		}
		flush_prefix(proto);
		feed_data_byte(proto, b);
		return;

	case PROTO_PLAY_OLD:
		if (b == (uint8_t)'b') {
			end_tune(proto);
			return;
		}
		push_note_byte(proto, b);
		return;

	case PROTO_PLAY_NEW:
		if (b == ASCII_DC1) {
			proto->state = PROTO_PLAY_NEW_CTRL;
			return;
		}
		if (b == (uint8_t)'#') {
			proto->state = PROTO_PLAY_NEW_HASH;
			return;
		}
		push_note_byte(proto, b);
		return;

	case PROTO_PLAY_NEW_HASH:
		if (b == ASCII_DC1) {
			proto->state = PROTO_PLAY_NEW_CTRL;
			return;
		}
		proto->state = PROTO_PLAY_NEW;
		if (b == (uint8_t)'@') {
			/* BBN Logo sends "#@" to silence the new box before ^Q space. */
			proto->beat_len = 0;
			return;
		}
		proto->voices = decode_new_box_voices(proto, b);
		proto->beat_len = 0;
		return;

	case PROTO_PLAY_NEW_CTRL:
		if (b == (uint8_t)' ') {
			end_tune(proto);
			return;
		}
		if (b == (uint8_t)'O' || b == (uint8_t)'J' || b == (uint8_t)'E') {
			end_tune(proto);
			proto->prefix[0] = ASCII_DC1;
			proto->prefix[1] = b;
			proto->prefix_len = 2;
			proto->port = (char)b;
			proto->state = PROTO_MATCH_NEW;
			return;
		}
		proto->state = PROTO_PLAY_NEW;
		push_note_byte(proto, b);
		return;
	}
}

void
protocol_init(Protocol *proto, const ProtocolCallbacks *cb, bool telnet)
{
	memset(proto, 0, sizeof *proto);
	if (cb != NULL)
		proto->cb = *cb;
	proto->telnet = telnet;
	proto->state = PROTO_PASS;
	proto->telnet_state = TELNET_DATA;
}

void
protocol_feed(Protocol *proto, const uint8_t *data, size_t len)
{
	size_t i;

	for (i = 0; i < len; i++) {
		uint8_t b = data[i];

		if (!proto->telnet) {
			feed_data_byte(proto, b);
			continue;
		}
		switch (proto->telnet_state) {
		case TELNET_DATA:
			if (b == TELNET_CMD_IAC) {
				proto->telnet_state = TELNET_IAC;
			} else {
				feed_data_byte(proto, b);
			}
			break;

		case TELNET_IAC:
			if (b == TELNET_CMD_IAC) {
				/* Escaped literal 0xFF in Telnet. */
				if (proto->state == PROTO_PASS) {
					uint8_t pair[2] = { TELNET_CMD_IAC, TELNET_CMD_IAC };
					emit_terminal(proto, pair, 2);
				}
				proto->telnet_state = TELNET_DATA;
			} else if (b == TELNET_CMD_WILL || b == TELNET_CMD_WONT
			           || b == TELNET_CMD_DO || b == TELNET_CMD_DONT) {
				uint8_t pair[2] = { TELNET_CMD_IAC, b };
				emit_terminal(proto, pair, 2);
				proto->telnet_state = TELNET_OPT;
			} else if (b == TELNET_CMD_SB) {
				uint8_t pair[2] = { TELNET_CMD_IAC, b };
				emit_terminal(proto, pair, 2);
				proto->telnet_state = TELNET_SB;
			} else {
				uint8_t pair[2] = { TELNET_CMD_IAC, b };
				emit_terminal(proto, pair, 2);
				proto->telnet_state = TELNET_DATA;
			}
			break;

		case TELNET_OPT:
			emit_terminal_byte(proto, b);
			proto->telnet_state = TELNET_DATA;
			break;

		case TELNET_SB:
			emit_terminal_byte(proto, b);
			if (b == TELNET_CMD_IAC)
				proto->telnet_state = TELNET_SB_IAC;
			break;

		case TELNET_SB_IAC:
			emit_terminal_byte(proto, b);
			proto->telnet_state = (b == TELNET_CMD_SE) ? TELNET_DATA : TELNET_SB;
			break;
		}
	}
}

void
protocol_flush(Protocol *proto)
{
	if (proto->state == PROTO_MATCH_OLD || proto->state == PROTO_MATCH_NEW)
		flush_prefix(proto);
}
