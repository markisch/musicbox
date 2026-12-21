/* TCP connections, shared across Windows and Unix.
 *
 * The caller supplies timeouts so a single thread can serve the upstream
 * PDP-10 connection and the local terminal client at once. */

#ifndef NET_H
#define NET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef intptr_t Socket;

#define NO_SOCKET ((Socket)-1)

/* Call net_start before and net_stop after all other functions. */
bool net_start(void);
void net_stop(void);

/* Connect to host and port, trying each resolved address for at most timeout
 * milliseconds.  Returns NO_SOCKET if none answers. */
Socket net_connect(const char *host, int port, int timeout);

/* Listen on loopback only.  Port 0 lets the OS pick a free port, returned by
 * net_port. */
Socket net_listen(int port);
int net_port(Socket socket);

/* Accept a pending connection on a listener found ready by net_wait. */
Socket net_accept(Socket listener);

/* Wait up to timeout milliseconds for any socket in sockets to become ready
 * for net_receive or net_accept.  NO_SOCKET entries are ignored. */
int net_wait(const Socket *sockets, bool *ready, int count, int timeout);

/* Receive up to size bytes.  Returns 0 when the peer closes the connection. */
size_t net_receive(Socket socket, void *buffer, size_t size);

/* Send all size bytes.  Returns false if the connection ends. */
bool net_send(Socket socket, const void *data, size_t size);

void net_close(Socket socket);

#endif
