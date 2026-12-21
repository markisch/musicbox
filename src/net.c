/* TCP connections for Windows and Unix, see net.h. */

#ifdef _WIN32

#include <winsock2.h>
#include <ws2tcpip.h>

#else

#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE /* for SO_NOSIGPIPE on macOS */

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#endif

#include "net.h"

#include <stdio.h>
#include <string.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#ifdef _WIN32

typedef SOCKET NativeSocket;

bool
net_start(void)
{
	WSADATA data;

	return WSAStartup(MAKEWORD(2, 2), &data) == 0;
}

void
net_stop(void)
{
	WSACleanup();
}

void
net_close(Socket socket)
{
	closesocket((NativeSocket)socket);
}

static bool
set_blocking(NativeSocket socket, bool blocking)
{
	u_long nonblocking = !blocking;

	return ioctlsocket(socket, FIONBIO, &nonblocking) == 0;
}

static bool
connect_is_pending(void)
{
	return WSAGetLastError() == WSAEWOULDBLOCK;
}

static bool
was_interrupted(void)
{
	return false;
}

#else

typedef int NativeSocket;

bool
net_start(void)
{
	return true;
}

void
net_stop(void)
{
}

void
net_close(Socket socket)
{
	close((NativeSocket)socket);
}

static bool
set_blocking(NativeSocket socket, bool blocking)
{
	int flags = fcntl(socket, F_GETFL);

	if (flags < 0)
		return false;
	flags = blocking ? flags & ~O_NONBLOCK : flags | O_NONBLOCK;
	return fcntl(socket, F_SETFL, flags) == 0;
}

static bool
connect_is_pending(void)
{
	return errno == EINPROGRESS;
}

static bool
was_interrupted(void)
{
	return errno == EINTR;
}

#endif

static struct timeval
milliseconds(int count)
{
	struct timeval time;

	time.tv_sec = count / 1000;
	time.tv_usec = (count % 1000) * 1000;
	return time;
}

/* Disable Nagle's algorithm so interactive keystrokes and echoes go out at
 * once. */
static void
set_options(NativeSocket socket)
{
	int on = 1;

	setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof on);
#ifdef SO_NOSIGPIPE
	setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, (const char *)&on, sizeof on);
#endif
}

static bool
finish_connect(NativeSocket socket, int timeout)
{
	struct timeval time = milliseconds(timeout);
	fd_set made, failed;
	int error = 0;
	socklen_t size = sizeof error;

	FD_ZERO(&made);
	FD_SET(socket, &made);
	failed = made;
	if (select((int)socket + 1, NULL, &made, &failed, &time) <= 0)
		return false;
	if (getsockopt(socket, SOL_SOCKET, SO_ERROR, (char *)&error, &size) != 0)
		return false;
	return error == 0 && FD_ISSET(socket, &made);
}

static Socket
connect_to_address(const struct addrinfo *address, int timeout)
{
	Socket result = (Socket)socket(address->ai_family, address->ai_socktype,
	                               address->ai_protocol);
	NativeSocket native = (NativeSocket)result;

	if (result == NO_SOCKET)
		return NO_SOCKET;
	if (set_blocking(native, false)
	    && (connect(native, address->ai_addr, (socklen_t)address->ai_addrlen) == 0
	        || (connect_is_pending() && finish_connect(native, timeout)))
	    && set_blocking(native, true)) {
		set_options(native);
		return result;
	}
	net_close(result);
	return NO_SOCKET;
}

Socket
net_connect(const char *host, int port, int timeout)
{
	struct addrinfo hints, *addresses, *address;
	char service[16];
	Socket result = NO_SOCKET;

	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	snprintf(service, sizeof service, "%d", port);
	if (getaddrinfo(host, service, &hints, &addresses) != 0)
		return NO_SOCKET;
	for (address = addresses; address != NULL; address = address->ai_next) {
		result = connect_to_address(address, timeout);
		if (result != NO_SOCKET)
			break;
	}
	freeaddrinfo(addresses);
	return result;
}

Socket
net_listen(int port)
{
	struct sockaddr_in address;
	Socket result = (Socket)socket(AF_INET, SOCK_STREAM, 0);
	NativeSocket native = (NativeSocket)result;

	if (result == NO_SOCKET)
		return NO_SOCKET;
#ifndef _WIN32
	{
		int on = 1;

		setsockopt(native, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
	}
#endif
	memset(&address, 0, sizeof address);
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	address.sin_port = htons((unsigned short)port);
	if (bind(native, (struct sockaddr *)&address, sizeof address) == 0
	    && listen(native, 5) == 0)
		return result;
	net_close(result);
	return NO_SOCKET;
}

int
net_port(Socket socket)
{
	struct sockaddr_in address;
	socklen_t size = sizeof address;

	if (getsockname((NativeSocket)socket, (struct sockaddr *)&address, &size) != 0)
		return 0;
	return ntohs(address.sin_port);
}

Socket
net_accept(Socket listener)
{
	Socket result = (Socket)accept((NativeSocket)listener, NULL, NULL);

	if (result != NO_SOCKET)
		set_options((NativeSocket)result);
	return result;
}

int
net_wait(const Socket *sockets, bool *ready, int count, int timeout)
{
	struct timeval time = milliseconds(timeout);
	Socket highest = NO_SOCKET;
	fd_set set;
	int found, i;

	FD_ZERO(&set);
	for (i = 0; i < count; i++) {
		ready[i] = false;
		if (sockets[i] == NO_SOCKET)
			continue;
		FD_SET((NativeSocket)sockets[i], &set);
		if (sockets[i] > highest)
			highest = sockets[i];
	}
#ifdef _WIN32
	if (highest == NO_SOCKET) {
		Sleep((DWORD)timeout);
		return 0;
	}
#endif
	found = select((int)highest + 1, &set, NULL, NULL, &time);
	if (found <= 0)
		return 0;
	for (i = 0; i < count; i++)
		ready[i] = sockets[i] != NO_SOCKET
		           && FD_ISSET((NativeSocket)sockets[i], &set);
	return found;
}

size_t
net_receive(Socket socket, void *buffer, size_t size)
{
	int count;

	do
		count = (int)recv((NativeSocket)socket, buffer, (int)size, 0);
	while (count < 0 && was_interrupted());
	return count > 0 ? (size_t)count : 0;
}

bool
net_send(Socket socket, const void *data, size_t size)
{
	const char *next = data;

	while (size > 0) {
		int count = (int)send((NativeSocket)socket, next, (int)size, MSG_NOSIGNAL);

		if (count < 0 && was_interrupted())
			continue;
		if (count <= 0)
			return false;
		next += count;
		size -= (size_t)count;
	}
	return true;
}
