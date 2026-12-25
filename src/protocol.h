/* Streaming parser for the MIT Logo music box serial protocols.
 *
 * Both the old (Minsky) box and the new (Thornton) 4-port box sat in-line on a
 * terminal serial line.  Normal text passes through to the terminal until a
 * box start header is recognized; note bytes are then decoded beat by beat
 * until the closing trailer restores the terminal. */

#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	PROTO_MAX_VOICES = 4,
	PROTO_PREFIX_MAX = 20
};

typedef enum ProtocolBox {
	PROTO_BOX_NONE = 0,
	PROTO_BOX_OLD,
	PROTO_BOX_NEW
} ProtocolBox;

typedef struct ProtocolCallbacks {
	void *user;
	void (*on_terminal)(void *user, const uint8_t *data, size_t len);
	void (*on_tune_start)(void *user, ProtocolBox box, int voices, char port);
	void (*on_beat)(void *user, const uint8_t *indices, int voices);
	void (*on_tune_end)(void *user);
	void (*on_reset)(void *user, ProtocolBox box);
} ProtocolCallbacks;

typedef enum ProtocolState {
	PROTO_PASS = 0,
	PROTO_MATCH_OLD,
	PROTO_OLD_PAD,
	PROTO_MATCH_NEW,
	PROTO_PLAY_OLD,
	PROTO_PLAY_NEW,
	PROTO_PLAY_NEW_CTRL,
	PROTO_PLAY_NEW_HASH
} ProtocolState;

typedef enum TelnetState {
	TELNET_DATA = 0,
	TELNET_IAC,
	TELNET_OPT,
	TELNET_SB,
	TELNET_SB_IAC
} TelnetState;

typedef struct Protocol {
	ProtocolCallbacks cb;
	bool telnet;
	ProtocolState state;
	TelnetState telnet_state;
	ProtocolBox active_box;
	int voices;
	char port;
	bool old_is_reset;
	int old_pad_spaces;
	uint8_t prefix[PROTO_PREFIX_MAX];
	size_t prefix_len;
	uint8_t beat[PROTO_MAX_VOICES];
	int beat_len;
	uint32_t new_assumptions;
} Protocol;

/* Initialize the parser.  If telnet is true, Telnet IAC sequences are passed
 * through to on_terminal without entering the music box state machine. */
void protocol_init(Protocol *proto, const ProtocolCallbacks *cb, bool telnet);

/* Feed raw bytes arriving from the PDP-10 serial line. */
void protocol_feed(Protocol *proto, const uint8_t *data, size_t len);

/* Flush any buffered partial prefix to on_terminal, for example when the
 * connection closes. */
void protocol_flush(Protocol *proto);

#endif
