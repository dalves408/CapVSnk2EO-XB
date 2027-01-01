/*
 * net_compat.h -- the Winsock names nvnet_link.c and nvnet_nat.c use, on BSD
 * sockets (POSIX hosts). Windows includes winsock2.h instead.
 */
#ifndef NET_COMPAT_H
#define NET_COMPAT_H
#if !defined(_WIN32)
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <ifaddrs.h>
#include <net/if.h>
#include "xbox_winnt.h"

typedef int SOCKET;
#define INVALID_SOCKET   (-1)
#define SOCKET_ERROR     (-1)
#define closesocket      close
#define ioctlsocket      ioctl
#define WSAGetLastError() errno
#define WSAEWOULDBLOCK   EWOULDBLOCK
#define WSAECONNRESET    ECONNRESET
#define SD_SEND          SHUT_WR
/* Not inherited by a program the game starts, as WSA_FLAG_NO_HANDLE_INHERIT. */
#define WSASocketW(af, type, proto, info, g, flags) socket((af), (type) | SOCK_CLOEXEC, (proto))
/* A send on a connection the server closed must fail, not raise SIGPIPE. */
#define send(s, b, l, f) send((s), (b), (l), (f) | MSG_NOSIGNAL)
#endif
#endif
