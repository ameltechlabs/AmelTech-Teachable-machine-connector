#pragma once
#include <cstddef>
#define IPPROTO_TCP 6
#define SOL_SOCKET 0xfff
#define SO_KEEPALIVE 8
#define TCP_NODELAY 1
#define TCP_KEEPIDLE 3
#define TCP_KEEPINTVL 4
#define TCP_KEEPCNT 5
int setsockopt(int, int, int, const void *, unsigned);
