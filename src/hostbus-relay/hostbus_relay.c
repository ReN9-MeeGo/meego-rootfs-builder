/*
 * hostbus-relay: lets libdbus clients in a user namespace reach the host
 * system bus.
 *
 * libdbus sends its namespaced uid in AUTH EXTERNAL, which the host bus
 * rejects because it sees the real uid. Runs on the host, listens on a
 * socket that is bound into the container, rewrites that uid to its own
 * and refuses unix fd passing (the bytes are spliced, fds can't follow).
 *
 * usage: hostbus-relay LISTEN_SOCKET [BUS_SOCKET]
 *
 * Static build for the host (aarch64), result in ut-host/:
 *   aarch64-linux-gnu-gcc -O2 -Wall -Wextra -static -o hostbus-relay hostbus_relay.c
 */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int write_all(int fd, const char *p, size_t n)
{
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

static int connect_bus(const char *path)
{
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return -1;
    strncpy(a.sun_path, path, sizeof a.sun_path - 1);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Handles one client line of the auth phase. Returns 1 after BEGIN. */
static int auth_line(int cli, int bus, const char *line, size_t len)
{
    char out[128];

    if (len >= 14 && !strncmp(line, "AUTH EXTERNAL ", 14)) {
        char hex[32] = "", dec[16];
        int i, n = snprintf(dec, sizeof dec, "%u", (unsigned)getuid());
        for (i = 0; i < n; i++)
            sprintf(hex + 2 * i, "%02x", (unsigned char)dec[i]);
        n = snprintf(out, sizeof out, "AUTH EXTERNAL %s\r\n", hex);
        return write_all(bus, out, (size_t)n) < 0 ? -1 : 0;
    }
    if (len >= 17 && !strncmp(line, "NEGOTIATE_UNIX_FD", 17))
        return write_all(cli, "ERROR\r\n", 7) < 0 ? -1 : 0;
    if (write_all(bus, line, len) < 0 || write_all(bus, "\r\n", 2) < 0)
        return -1;
    return len == 5 && !strncmp(line, "BEGIN", 5);
}

static void serve(int cli, const char *bus_path)
{
    char buf[65536];
    size_t have = 0;
    int bus = connect_bus(bus_path), authed = 0, first = 1;
    struct pollfd p[2];

    if (bus < 0)
        return;
    p[0] = (struct pollfd){ .fd = cli, .events = POLLIN };
    p[1] = (struct pollfd){ .fd = bus, .events = POLLIN };

    for (;;) {
        if (poll(p, 2, -1) < 0) {
            if (errno == EINTR)
                continue;
            return;
        }
        if (p[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            ssize_t r = read(bus, buf + sizeof buf / 2, sizeof buf / 2);
            if (r <= 0 || write_all(cli, buf + sizeof buf / 2, (size_t)r) < 0)
                return;
        }
        if (!(p[0].revents & (POLLIN | POLLHUP | POLLERR)))
            continue;
        if (authed) {
            ssize_t r = read(cli, buf, sizeof buf);
            if (r <= 0 || write_all(bus, buf, (size_t)r) < 0)
                return;
            continue;
        }
        /* Auth phase: line based, only the lower half of buf is used. */
        ssize_t r = read(cli, buf + have, sizeof buf / 2 - have);
        if (r <= 0)
            return;
        have += (size_t)r;
        if (first) {
            /* The leading NUL byte carries the credentials. */
            if (buf[0] != '\0' || write_all(bus, buf, 1) < 0)
                return;
            memmove(buf, buf + 1, --have);
            first = 0;
        }
        for (;;) {
            char *nl = memchr(buf, '\n', have);
            size_t len;
            if (!nl)
                break;
            len = (size_t)(nl - buf);
            if (len && buf[len - 1] == '\r')
                len--;
            int a = auth_line(cli, bus, buf, len);
            if (a < 0)
                return;
            have -= (size_t)(nl + 1 - buf);
            memmove(buf, nl + 1, have);
            if (a) {
                authed = 1;
                if (have && write_all(bus, buf, have) < 0)
                    return;
                have = 0;
                break;
            }
        }
        if (!authed && have == sizeof buf / 2)
            return;
    }
}

int main(int argc, char **argv)
{
    const char *bus = argc > 2 ? argv[2] : "/run/dbus/system_bus_socket";
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    int lfd;

    if (argc < 2) {
        fprintf(stderr, "usage: %s LISTEN_SOCKET [BUS_SOCKET]\n", argv[0]);
        return 2;
    }
    signal(SIGCHLD, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    lfd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    strncpy(a.sun_path, argv[1], sizeof a.sun_path - 1);
    unlink(argv[1]);
    if (lfd < 0 || bind(lfd, (struct sockaddr *)&a, sizeof a) < 0 ||
        listen(lfd, 16) < 0) {
        perror("hostbus-relay");
        return 1;
    }
    for (;;) {
        int c = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
        if (c < 0) {
            if (errno == EINTR)
                continue;
            perror("accept");
            return 1;
        }
        if (fork() == 0) {
            close(lfd);
            serve(c, bus);
            _exit(0);
        }
        close(c);
    }
}
