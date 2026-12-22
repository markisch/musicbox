/* musicbox: MIT Logo music box emulator for Open SIMH's pdp10-ka and ITS.
 *
 * Sits in-line between a telnet client and a pdp10-ka terminal line (such as
 * tk on port 10000 or mty on port 10003), forwarding ordinary terminal traffic
 * while decoding and playing music box sequences through SDL2. */

#include "audio.h"
#include "log.h"
#include "net.h"
#include "protocol.h"
#include "synth.h"

#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
	DEFAULT_LISTEN_PORT = 10023,
	DEFAULT_UPSTREAM_PORT = 10000,
	SAMPLE_BUF_CAP = 32768
};

static volatile sig_atomic_t stop_requested;

static void
on_signal(int sig)
{
	(void)sig;
	stop_requested = 1;
}

typedef struct App {
	Synth synth;
	Audio audio;
	Logger logger;
	Socket client;
	bool client_alive;
	int16_t samples[SAMPLE_BUF_CAP];
} App;

static void
cb_terminal(void *user, const uint8_t *data, size_t len)
{
	App *app = user;

	if (app->client != NO_SOCKET && app->client_alive) {
		if (!net_send(app->client, data, len))
			app->client_alive = false;
	}
}

static void
cb_tune_start(void *user, ProtocolBox box, int voices, char port)
{
	App *app = user;
	const char *kind = (box == PROTO_BOX_OLD) ? "old" : "new";

	if (box == PROTO_BOX_NEW)
		log_event(&app->logger, "tune start (%s box, port %c, %d voices)",
		          kind, port, voices);
	else
		log_event(&app->logger, "tune start (%s box, %d voices)",
		          kind, voices);
	synth_begin_tune(&app->synth, voices);
}

static void
cb_beat(void *user, const uint8_t *indices, int voices)
{
	App *app = user;
	size_t n;

	(void)voices;
	n = synth_render_beat(&app->synth, indices, app->samples, SAMPLE_BUF_CAP);
	audio_write(&app->audio, app->samples, n);
	log_assumptions(&app->logger, &app->synth.new_assumptions);
}

static void
cb_tune_end(void *user)
{
	App *app = user;
	size_t n;

	log_event(&app->logger, "tune end");
	n = synth_end_tune(&app->synth, app->samples, SAMPLE_BUF_CAP);
	audio_write(&app->audio, app->samples, n);
	log_assumptions(&app->logger, &app->synth.new_assumptions);
}

static void
cb_reset(void *user, ProtocolBox box)
{
	App *app = user;
	const char *kind = (box == PROTO_BOX_OLD) ? "old" : "new";

	log_event(&app->logger, "reset (%s box)", kind);
	synth_reset(&app->synth);
	audio_clear(&app->audio);
}

static void
usage(FILE *out)
{
	fprintf(out,
	        "usage: musicbox [-b baud] [-d] [-f file] [-h] [-l port] [-n] [-p port] [-w file] [host]\n"
	        "  -b baud   serial line speed in bits/sec (default 300)\n"
	        "  -d        print protocol events and first-time assumptions\n"
	        "  -f file   play a captured raw stream file and exit\n"
	        "  -h        show this help\n"
	        "  -l port   local port for your telnet client (default %d)\n"
	        "  -n        disable audio playback\n"
	        "  -p port   pdp10-ka terminal port (default %d)\n"
	        "  -w file   save played audio to a WAV file\n"
	        "  host      computer running pdp10-ka (default 127.0.0.1)\n",
	        DEFAULT_LISTEN_PORT, DEFAULT_UPSTREAM_PORT);
}

static int
run_file(App *app, const char *path)
{
	FILE *f = fopen(path, "rb");
	Protocol proto;
	ProtocolCallbacks cb;
	uint8_t buf[1024];
	size_t n;

	if (f == NULL) {
		fprintf(stderr, "musicbox: cannot open %s\n", path);
		return EXIT_FAILURE;
	}
	cb.user = app;
	cb.on_terminal = NULL;
	cb.on_tune_start = cb_tune_start;
	cb.on_beat = cb_beat;
	cb.on_tune_end = cb_tune_end;
	cb.on_reset = cb_reset;
	protocol_init(&proto, &cb, false);

	while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
		protocol_feed(&proto, buf, n);
		log_assumptions(&app->logger, &proto.new_assumptions);
	}
	protocol_flush(&proto);
	log_assumptions(&app->logger, &proto.new_assumptions);
	fclose(f);
	audio_drain(&app->audio);
	return EXIT_SUCCESS;
}

static int
run_proxy(App *app, const char *host, int upstream_port, int listen_port)
{
	Socket listener;
	Socket upstream = NO_SOCKET;
	Protocol proto;
	ProtocolCallbacks cb;
	uint8_t buf[1024];

	if (!net_start()) {
		fprintf(stderr, "musicbox: network initialization failed\n");
		return EXIT_FAILURE;
	}
	listener = net_listen(listen_port);
	if (listener == NO_SOCKET) {
		fprintf(stderr, "musicbox: cannot listen on port %d\n", listen_port);
		net_stop();
		return EXIT_FAILURE;
	}
	fprintf(stderr, "musicbox: listening on 127.0.0.1:%d, upstream %s:%d\n",
	        net_port(listener), host, upstream_port);

	cb.user = app;
	cb.on_terminal = cb_terminal;
	cb.on_tune_start = cb_tune_start;
	cb.on_beat = cb_beat;
	cb.on_tune_end = cb_tune_end;
	cb.on_reset = cb_reset;
	protocol_init(&proto, &cb, true);

	while (!stop_requested) {
		Socket sockets[3];
		bool ready[3];
		int count;

		if (app->client == NO_SOCKET) {
			sockets[0] = listener;
			count = 1;
			if (net_wait(sockets, ready, count, 200) > 0 && ready[0]) {
				Socket accepted = net_accept(listener);

				if (accepted == NO_SOCKET)
					continue;
				upstream = net_connect(host, upstream_port, 2000);
				if (upstream == NO_SOCKET) {
					const char msg[] = "musicbox: cannot connect to pdp10-ka\r\n";
					net_send(accepted, msg, sizeof msg - 1);
					net_close(accepted);
					log_event(&app->logger, "upstream %s:%d refused",
					          host, upstream_port);
					continue;
				}
				app->client = accepted;
				app->client_alive = true;
				protocol_init(&proto, &cb, true);
				synth_reset(&app->synth);
				log_event(&app->logger, "client connected to %s:%d",
				          host, upstream_port);
			}
			continue;
		}

		sockets[0] = app->client;
		sockets[1] = upstream;
		count = 2;
		if (net_wait(sockets, ready, count, 50) <= 0) {
			/* Flush a buffered partial prefix (such as a typed 'c') once the
			 * line goes idle so interactive echoing is not delayed. */
			protocol_flush(&proto);
			continue;
		}

		if (ready[0]) {
			size_t n = net_receive(app->client, buf, sizeof buf);

			if (n == 0 || !net_send(upstream, buf, n)) {
				app->client_alive = false;
			}
		}
		if (ready[1] && app->client_alive) {
			size_t n = net_receive(upstream, buf, sizeof buf);

			if (n == 0) {
				protocol_flush(&proto);
				app->client_alive = false;
			} else {
				protocol_feed(&proto, buf, n);
				log_assumptions(&app->logger, &proto.new_assumptions);
			}
		}

		if (!app->client_alive) {
			log_event(&app->logger, "session closed");
			net_close(app->client);
			net_close(upstream);
			app->client = NO_SOCKET;
			upstream = NO_SOCKET;
			audio_clear(&app->audio);
			synth_reset(&app->synth);
		}
	}

	if (app->client != NO_SOCKET)
		net_close(app->client);
	if (upstream != NO_SOCKET)
		net_close(upstream);
	net_close(listener);
	net_stop();
	return EXIT_SUCCESS;
}

static bool
parse_int(const char *s, int *out)
{
	char *end = NULL;
	long val;

	if (s == NULL || *s == '\0')
		return false;
	val = strtol(s, &end, 10);
	if (*end != '\0' || val < 0 || val > 65535)
		return false;
	*out = (int)val;
	return true;
}

int
main(int argc, char **argv)
{
	double baud = 300.0;
	bool debug = false;
	bool no_audio = false;
	int listen_port = DEFAULT_LISTEN_PORT;
	int upstream_port = DEFAULT_UPSTREAM_PORT;
	const char *host = "127.0.0.1";
	const char *file_path = NULL;
	const char *wav_path = NULL;
	App app;
	char err[256];
	int i, status;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			usage(stdout);
			return EXIT_SUCCESS;
		} else if (strcmp(argv[i], "-d") == 0) {
			debug = true;
		} else if (strcmp(argv[i], "-n") == 0) {
			no_audio = true;
		} else if (strcmp(argv[i], "-b") == 0 && i + 1 < argc) {
			baud = strtod(argv[++i], NULL);
			if (baud <= 0.0) {
				fprintf(stderr, "musicbox: invalid baud rate\n");
				return EXIT_FAILURE;
			}
		} else if (strcmp(argv[i], "-l") == 0 && i + 1 < argc) {
			if (!parse_int(argv[++i], &listen_port)) {
				fprintf(stderr, "musicbox: invalid listen port\n");
				return EXIT_FAILURE;
			}
		} else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
			if (!parse_int(argv[++i], &upstream_port)) {
				fprintf(stderr, "musicbox: invalid upstream port\n");
				return EXIT_FAILURE;
			}
		} else if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
			file_path = argv[++i];
		} else if (strcmp(argv[i], "-w") == 0 && i + 1 < argc) {
			wav_path = argv[++i];
		} else if (argv[i][0] == '-') {
			fprintf(stderr, "musicbox: unknown option %s\n", argv[i]);
			usage(stderr);
			return EXIT_FAILURE;
		} else {
			host = argv[i];
		}
	}

	memset(&app, 0, sizeof app);
	app.client = NO_SOCKET;
	log_init(&app.logger, debug ? stderr : NULL);
	synth_init(&app.synth, baud);

	if (!audio_open(&app.audio, !no_audio, wav_path, err, sizeof err)) {
		fprintf(stderr, "musicbox: %s\n", err);
		return EXIT_FAILURE;
	}

	signal(SIGINT, on_signal);
#ifdef SIGTERM
	signal(SIGTERM, on_signal);
#endif

	if (file_path != NULL)
		status = run_file(&app, file_path);
	else
		status = run_proxy(&app, host, upstream_port, listen_port);

	audio_close(&app.audio);
	return status;
}
