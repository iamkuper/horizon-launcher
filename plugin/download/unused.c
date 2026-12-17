// Сетевая часть mbedTLS не используется: соединением занимается main.c.
#define UNUSED(name) int name(void) { return -1; }
UNUSED(accept) UNUSED(bind) UNUSED(close) UNUSED(connect) UNUSED(freeaddrinfo) UNUSED(getaddrinfo)
UNUSED(getsockname) UNUSED(getsockopt) UNUSED(listen) UNUSED(read) UNUSED(recvfrom) UNUSED(select)
UNUSED(setsockopt) UNUSED(shutdown) UNUSED(signal) UNUSED(socket) UNUSED(write)
