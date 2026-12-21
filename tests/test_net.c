/* Loopback tests for the TCP wrapper. */

#include "check.h"
#include "net.h"

#include <string.h>

static bool
is_ready(Socket socket, int timeout)
{
	bool ready;

	net_wait(&socket, &ready, 1, timeout);
	return ready;
}

static size_t
receive_all(Socket socket, char *buffer, size_t size)
{
	size_t count = 0;

	while (count < size && is_ready(socket, 5000)) {
		size_t more = net_receive(socket, buffer + count, size - count);

		if (more == 0)
			break;
		count += more;
	}
	return count;
}

static void
test_exchange(const char *host)
{
	Socket listener = net_listen(0);
	Socket client, server;
	char buffer[8];

	CHECK(listener != NO_SOCKET);
	CHECK_EQUAL(is_ready(listener, 0), false);
	client = net_connect(host, net_port(listener), 5000);
	CHECK(client != NO_SOCKET);
	CHECK_EQUAL(is_ready(listener, 5000), true);
	server = net_accept(listener);
	CHECK(server != NO_SOCKET);

	CHECK_EQUAL(is_ready(server, 0), false);
	CHECK_EQUAL(net_send(client, "request", 7), true);
	CHECK_EQUAL(receive_all(server, buffer, 7), 7);
	CHECK_EQUAL(memcmp(buffer, "request", 7), 0);
	CHECK_EQUAL(net_send(server, "answer", 6), true);
	CHECK_EQUAL(receive_all(client, buffer, 6), 6);
	CHECK_EQUAL(memcmp(buffer, "answer", 6), 0);

	net_close(client);
	CHECK_EQUAL(is_ready(server, 5000), true);
	CHECK_EQUAL(net_receive(server, buffer, sizeof buffer), 0);
	net_close(server);
	net_close(listener);
}

static void
test_wait_for_several(void)
{
	Socket sockets[3];
	bool ready[3];
	Socket client;

	sockets[0] = net_listen(0);
	sockets[1] = NO_SOCKET;
	sockets[2] = net_listen(0);
	client = net_connect("127.0.0.1", net_port(sockets[2]), 5000);
	CHECK_EQUAL(net_wait(sockets, ready, 3, 5000), 1);
	CHECK_EQUAL(ready[0], false);
	CHECK_EQUAL(ready[1], false);
	CHECK_EQUAL(ready[2], true);
	net_close(client);
	net_close(sockets[0]);
	net_close(sockets[2]);

	CHECK_EQUAL(net_wait(&sockets[1], ready, 1, 1), 0);
}

static void
test_no_answer(void)
{
	Socket listener = net_listen(0);
	int port = net_port(listener);

	net_close(listener);
	CHECK(net_connect("127.0.0.1", port, 200) == NO_SOCKET);
}

static void
test_port_taken(void)
{
	Socket listener = net_listen(0);

	CHECK(net_listen(net_port(listener)) == NO_SOCKET);
	net_close(listener);
}

int
main(void)
{
	CHECK_EQUAL(net_start(), true);
	test_exchange("127.0.0.1");
	test_exchange("localhost");
	test_wait_for_several();
	test_no_answer();
	test_port_taken();
	net_stop();
	return check_result();
}
