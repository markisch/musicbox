/* Streaming parser for the MIT Logo music box serial protocols, see protocol.h.
 *
 * Frame formats come from LLOGO; MUSIC 13 (PLYTUN, OLDMUSIC, NEWMUSIC).
 *   Old (Minsky) box tune:
 *     "cg     " + ('d'..'g' for 1..4 voices) + " a       " + notes + 'b'
 *   Old box reset:
 *     "cg     G A       B"
 *   New (Thornton) box tune:
 *     0x11 + ('O'|'J'|'E') + "#0    #" + ('S'->1, '"'->2, '0'->4) + notes + 0x11 ' '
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
static const char old_tail[] = " a       ";
static const char old_reset_tail[] = " A       B";
static const char new_mid[] = "#0    #";

static void
note_assumption(Protocol *proto, int number)
{
	if (number >= 1 && number < 32)
		proto->new_assumptions |= (uint32_t)1 << number;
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
	proto->pending_bang = false;
	proto->esc_state = 0;
	proto->state = PROTO_PASS;
}

static void
start_tune(Protocol *proto, ProtocolBox box, int voices, char port)
{
	proto->active_box = box;
	proto->voices = voices;
	proto->port = port;
	proto->beat_len = 0;
	proto->pending_bang = false;
	proto->esc_state = 0;
	proto->prefix_len = 0;
	proto->state = (box == PROTO_BOX_OLD) ? PROTO_PLAY_OLD : PROTO_PLAY_NEW;
	if (proto->cb.on_tune_start != NULL)
		proto->cb.on_tune_start(proto->cb.user, box, voices, port);
}

static void
emit_note_index(Protocol *proto, uint8_t idx)
{
	if (idx == 3)
		note_assumption(proto, 2);
	proto->beat[proto->beat_len++] = idx;
	if (proto->beat_len >= proto->voices) {
		if (proto->cb.on_beat != NULL)
			proto->cb.on_beat(proto->cb.user, proto->beat, proto->voices);
		proto->beat_len = 0;
	}
}

static void
flush_pending_bang(Protocol *proto)
{
	if (proto->pending_bang) {
		proto->pending_bang = false;
		emit_note_index(proto, 1);
	}
}

static void
end_tune(Protocol *proto)
{
	flush_pending_bang(proto);
	proto->state = PROTO_PASS;
	proto->active_box = PROTO_BOX_NONE;
	proto->beat_len = 0;
	if (proto->cb.on_tune_end != NULL)
		proto->cb.on_tune_end(proto->cb.user);
}

static bool
consume_escape(Protocol *proto, uint8_t b)
{
	if (proto->esc_state != 0) {
		if (proto->esc_state == 1) {
			if (b == (uint8_t)'[')
				proto->esc_state = 2; /* ANSI CSI */
			else if (b == (uint8_t)'Y')
				proto->esc_state = 3; /* VT52 ESC Y <row> <col> */
			else
				proto->esc_state = 0;
		} else if (proto->esc_state == 2) {
			if (b >= 0x40 && b <= 0x7E)
				proto->esc_state = 0;
		} else if (proto->esc_state == 3) {
			proto->esc_state = 4;
		} else {
			proto->esc_state = 0;
		}
		note_assumption(proto, 5);
		return true;
	}
	if (b == 0x1B) {
		proto->esc_state = 1;
		note_assumption(proto, 5);
		return true;
	}
	return false;
}

static void
push_note_byte(Protocol *proto, uint8_t b)
{
	if (consume_escape(proto, b))
		return;
	if (proto->pending_bang) {
		if (b == (uint8_t)'\r' || b == (uint8_t)'\n') {
			/* Without ITS image mode, the terminal driver wraps long lines
			 * with "!\r\n".  Drop the continuation '!' so it neither sounds
			 * as a boom nor shifts voice alignment. */
			proto->pending_bang = false;
			note_assumption(proto, 5);
			return;
		}
		flush_pending_bang(proto);
	}
	if (b == ASCII_US || b == 0) {
		/* Assumption 1: 0x1F (octal 37, documented in MUSIC 13) and NUL are
		 * ignored inside a tune. */
		note_assumption(proto, 1);
		return;
	}
	if (b == (uint8_t)'!') {
		proto->pending_bang = true;
		return;
	}
	if (b >= 32 && b <= 95) {
		emit_note_index(proto, (uint8_t)(b - 32));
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
		/* ITS can wrap a line right inside "cg     e a       " with "!\r\n"
		 * (and optional VT52/ANSI escape codes) when image mode is off. */
		if (proto->prefix_len >= 2) {
			if (consume_escape(proto, b))
				return;
			if (proto->pending_bang) {
				if (b == (uint8_t)'\r' || b == (uint8_t)'\n') {
					proto->pending_bang = false;
					note_assumption(proto, 5);
					return;
				}
				flush_prefix(proto);
				emit_terminal_byte(proto, (uint8_t)'!');
				feed_data_byte(proto, b);
				return;
			}
			if (b == (uint8_t)'!') {
				proto->pending_bang = true;
				return;
			}
			if (b == (uint8_t)'\r' || b == (uint8_t)'\n' || b == 0x7F || b == 0) {
				note_assumption(proto, 5);
				return;
			}
		}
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
				if (proto->prefix_len == 17)
					start_tune(proto, PROTO_BOX_OLD, proto->voices, 0);
				return;
			}
			flush_prefix(proto);
			feed_data_byte(proto, b);
			return;
		}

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
		if (proto->prefix_len < 9) {
			if (b == (uint8_t)new_mid[proto->prefix_len - 2]) {
				proto->prefix[proto->prefix_len++] = b;
				return;
			}
			flush_prefix(proto);
			feed_data_byte(proto, b);
			return;
		}
		if (proto->prefix_len == 9) {
			int voices;

			if (b == (uint8_t)'S') {
				voices = 1;
			} else if (b == (uint8_t)'"') {
				voices = 2;
			} else if (b == (uint8_t)'0') {
				voices = 4;
			} else {
				/* Assumption 3: unknown voice selector defaults to 4 voices,
				 * matching the fallback branch in MUSIC 13. */
				note_assumption(proto, 3);
				voices = 4;
			}
			start_tune(proto, PROTO_BOX_NEW, voices, proto->port);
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
		push_note_byte(proto, b);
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
