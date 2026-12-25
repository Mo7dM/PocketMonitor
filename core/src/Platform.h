// The few operating-system calls StreamCore needs, for Windows and macOS.
// Winsock names are kept, so the shared code reads the same on both.
#pragma once

#include <cstddef>

#ifdef _WIN32

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <bcrypt.h>

namespace pmon::detail {

inline bool randomBytes(void* out, size_t len) {
    return BCryptGenRandom(nullptr, static_cast<PUCHAR>(out), static_cast<ULONG>(len),
                           BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}

inline bool recvTimedOut() { return WSAGetLastError() == WSAETIMEDOUT; }

inline void setTimeout(SOCKET s, int option, int ms) {
    DWORD v = static_cast<DWORD>(ms);
    setsockopt(s, SOL_SOCKET, option, reinterpret_cast<const char*>(&v), sizeof(v));
}

inline void prepareSocket(SOCKET) {}
inline void prepareListener(SOCKET) {}

// True when a read (or accept) on s would not block.
inline bool waitReadable(SOCKET s, int ms) {
    fd_set rd;
    FD_ZERO(&rd);
    FD_SET(s, &rd);
    timeval tv{0, ms * 1000};
    return select(0, &rd, nullptr, nullptr, &tv) > 0;
}

} // namespace pmon::detail

#else

#include <arpa/inet.h>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

using SOCKET = int;
using BOOL = int;
constexpr SOCKET INVALID_SOCKET = -1;
constexpr BOOL TRUE = 1;
constexpr int SD_BOTH = SHUT_RDWR;
inline int closesocket(SOCKET s) { return close(s); }
inline int WSAGetLastError() { return errno; }

namespace pmon::detail {

inline bool randomBytes(void* out, size_t len) { arc4random_buf(out, len); return true; }

inline bool recvTimedOut() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }

inline void setTimeout(SOCKET s, int option, int ms) {
    timeval tv{ms / 1000, (ms % 1000) * 1000};
    setsockopt(s, SOL_SOCKET, option, &tv, sizeof(tv));
}

// We live inside Premiere's process: a phone that disconnects must not raise
// SIGPIPE (it would kill Premiere), and helper processes Premiere starts must
// not inherit our sockets (they would keep the port busy).
inline void prepareSocket(SOCKET s) {
    int on = 1;
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
    fcntl(s, F_SETFD, FD_CLOEXEC);
    fcntl(s, F_SETFL, 0); // blocking: accepted sockets inherit the listener's mode
}

// If a phone gives up between poll and accept, accept must fail instead of
// waiting for the next one, or stop() (and so quitting Premiere) would hang.
inline void prepareListener(SOCKET s) {
    prepareSocket(s);
    fcntl(s, F_SETFL, O_NONBLOCK);
}

// True when a read (or accept) on s would not block. poll, not select: Premiere
// can have more than FD_SETSIZE files open, which select can't handle.
inline bool waitReadable(SOCKET s, int ms) {
    pollfd p{s, POLLIN, 0};
    return poll(&p, 1, ms) > 0;
}

} // namespace pmon::detail

#endif
