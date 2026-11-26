/*
 * bme-shim - a stand-in for Nokia's closed BME (Battery Management Entity)
 * server, fed from the kernel's power_supply class.
 *
 * Problem: on Harmattan, every battery consumer talks to bme over libbmeipc:
 *            - QmBattery (libqmsystem2): sysuid's charging/low-battery logic,
 *              settings, ...
 *            - context-battery (battery-1.so): the Battery.* ContextKit keys
 *              behind the status-bar battery indicator
 *          The real bme (bme_RX-71) is an N9-only binary that drives the
 *          N9's charger and fuel-gauge chips directly, so it cannot run
 *          anywhere else.
 *
 * Solution: speak the libbmeipc protocol from /sys/class/power_supply. The
 *           kernel driver does the charging; this only reports. We refresh
 *           on power_supply uevents (NETLINK_KOBJECT_UEVENT) and on a slow
 *           timer.
 *
 * Protocol (reverse engineered from libbmeipc.so.0, bme_RX-71, bmestat,
 * battery-1.so and libqmsystem2 of DFL61 PR1.3, bme 1.0.20):
 *   - The server socket is /tmp/.bmesrv (AF_UNIX stream).
 *   - Every message in both directions is framed as
 *     { u32 magic = "SYNC" (0x434e5953 LE); i32 len; u8 data[len] }.
 *   - Handshake: the client sends the 8-byte cookie "BMentity"; the server
 *     answers with "\n" (len 1).
 *   - A request is { u16 type; u16 subtype; args... }. The reply is a status
 *     frame (i32); a status > 0 is the length of the body frame that
 *     follows. Errors are negative statuses.
 *       0x8003 BME_SYSMSG_GETSTAT -> 128 bytes, u32 stat[32], see below
 *       0x8000                    -> 8 bytes (server pid)
 *       0x3f   usetime query      -> 16 bytes, word 2 = remaining time
 *       0x32   current measurement start/stop -> status only
 *   - Events: /tmp/.bmeevt holds u32 counters { charge, charger, batmon,
 *     system }. The server bumps the counters and rewrites the file in place.
 *     Clients inotify-watch it (IN_CLOSE_WRITE) and bmeipc_eread() maps a
 *     changed counter to event bits 0x20/0x40/0x80/0x10.
 *
 * stat[] word meanings (bmestat labels; QmBattery getStat() indices):
 *    1 charger state    0 DISCONNECTED, 1 CONNECTED
 *    2 charger type     0 NONE, 1 USB100MA, 2 USB500MA, 3 USBWALL, 4 DYNAMO,
 *                       5 USB900MA (QmBattery debounces type 1, so we never
 *                       report it)
 *    3 charging state   0 STOPPED, 1 STARTED, 2 SPECIAL
 *    4 charging type    0 NONE, 1 LITHIUM
 *    5 charging time    minutes to full
 *    6 battery state    0 EMPTY, 1 LOW, 2 OK, 3 FULL
 *    7 battery type     1 SERVICE, 2 NICKEL, 3 LI4V1, 4 LI4V2, 5 LI4V35
 *    8 max level        bars (8 on the N9)
 *    9 cur level        bars
 *   11 time until low   minutes (context-battery Battery.TimeUntilLow)
 *   12 max capacity     mAh (QmBattery nominal capacity)
 *   13 cur capacity     mAh
 *   14 max voltage      mV
 *   15 cur voltage      mV
 *   16 pct level        %
 *   17 temperature      K
 *   18 current          mA
 *   19 cumulative current (QmBattery; reported as 0)
 *   20 last full cap    mAh
 *   22 condition        0 GOOD, 1 POOR, 0xff UNKNOWN
 *   Words 0, 10 and 21 are not read by any client we know of (10 gets the
 *   same value as 11).
 *
 * Build:  cc -O2 -Wall -o bme-shim bme_shim.c
 * Usage:  bme-shim [-f] [-v] [-i SECONDS] [-s SYSFS_DIR] [-l LOW%] [-e EMPTY%]
 *         bme-shim -p      print one stat the way bmestat does, then exit
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/netlink.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define SRV_PATH  "/tmp/.bmesrv"
#define EVT_PATH  "/tmp/.bmeevt"
#define COOKIE    "BMentity"
#define MAGIC     0x434e5953u /* "SYNC" */
#define MAX_CLIENTS 64
#define MAX_MSG   256

enum { EV_CHARGE, EV_CHARGER, EV_BATMON, EV_SYSTEM };

enum {
    S_CHARGER_STATE = 1, S_CHARGER_TYPE, S_CHARGING_STATE, S_CHARGING_TYPE,
    S_CHARGING_TIME, S_BAT_STATE, S_BAT_TYPE, S_MAX_BARS, S_CUR_BARS,
    S_TIME_EMPTY, S_TIME_LOW, S_MAX_CAP, S_CUR_CAP, S_MAX_VOLT, S_CUR_VOLT,
    S_PCT, S_TEMP, S_CURRENT, S_CUM_CURRENT, S_LAST_FULL, S_RES21,
    S_CONDITION, S_WORDS = 32
};

static const char *sysfs = "/sys/class/power_supply";
static int verbose, low_pct = 10, empty_pct = 3, interval = 30;
static uint32_t stat_now[S_WORDS];
static uint32_t ev_count[4];
static volatile sig_atomic_t quit;

static void logm(int lvl, const char *fmt, ...)
{
    va_list ap;
    if (lvl > verbose)
        return;
    va_start(ap, fmt);
    fputs("bme-shim: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

/* ---- power_supply ---------------------------------------------------- */

static int read_str(const char *dev, const char *attr, char *buf, size_t n)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s/%s", sysfs, dev, attr);
    FILE *f = fopen(p, "r");
    if (!f)
        return -1;
    if (!fgets(buf, n, f)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    buf[strcspn(buf, "\n")] = 0;
    return 0;
}

static int read_long(const char *dev, const char *attr, long *v)
{
    char b[64], *e;
    if (read_str(dev, attr, b, sizeof b))
        return -1;
    *v = strtol(b, &e, 10);
    return e == b ? -1 : 0;
}

static int is_charger_type(const char *t)
{
    return !strcmp(t, "Mains") || !strncmp(t, "USB", 3) || !strcmp(t, "Wireless");
}

/* USB_DCP/CDP/PD/Mains/Wireless count as a wall charger, a plain USB port
 * (SDP) as USB500MA. With no type to go on, report a wall charger. */
static uint32_t charger_kind(const char *type, const char *usb_type)
{
    char sel[32] = "";
    const char *o = strchr(usb_type, '['), *c = o ? strchr(o, ']') : NULL;
    if (o && c && c - o - 1 < (int)sizeof sel) {
        memcpy(sel, o + 1, c - o - 1);
        sel[c - o - 1] = 0;
    }
    if (!strcmp(type, "USB") || !strcmp(type, "USB_SDP") || !strcmp(sel, "SDP"))
        return 2;
    return 3;
}

struct supply {
    char bat[256];
    int connected;
    uint32_t ctype;
};

static void scan_supplies(struct supply *s)
{
    DIR *d = opendir(sysfs);
    struct dirent *e;
    memset(s, 0, sizeof *s);
    if (!d)
        return;
    while ((e = readdir(d))) {
        char type[32], ut[128] = "";
        long online = 0;
        if (e->d_name[0] == '.')
            continue;
        if (read_str(e->d_name, "type", type, sizeof type))
            continue;
        if (!strcmp(type, "Battery")) {
            /* prefer a node literally called "battery" */
            if (!s->bat[0] || !strcmp(e->d_name, "battery"))
                snprintf(s->bat, sizeof s->bat, "%s", e->d_name);
            continue;
        }
        if (read_long(e->d_name, "online", &online) || online <= 0)
            continue;
        read_str(e->d_name, "usb_type", ut, sizeof ut);
        /* Typed charger nodes say what is plugged in. MediaTek's
         * "mtk-*-charger" nodes are type Unknown but still flip online. */
        if (is_charger_type(type)) {
            s->connected = 1;
            s->ctype = charger_kind(type, ut);
        } else if (strstr(e->d_name, "charger") && online == 1) {
            s->connected = 1;
            if (!s->ctype)
                s->ctype = charger_kind(type, ut);
        }
    }
    closedir(d);
}

static void compute_stat(uint32_t *st)
{
    struct supply s;
    char status[32] = "", health[32] = "";
    long pct = -1, uv = 0, ua = 0, full = 0, design = 0, now = 0, temp = -1;
    long vmax = 0, ttf = -1;

    scan_supplies(&s);
    memset(st, 0, S_WORDS * sizeof *st);
    if (s.bat[0]) {
        const char *b = s.bat;
        read_str(b, "status", status, sizeof status);
        read_str(b, "health", health, sizeof health);
        read_long(b, "capacity", &pct);
        read_long(b, "voltage_now", &uv);
        if (read_long(b, "current_now", &ua))
            read_long(b, "current_avg", &ua);
        read_long(b, "charge_full", &full);
        read_long(b, "charge_full_design", &design);
        if (read_long(b, "charge_now", &now))
            read_long(b, "charge_counter", &now);
        read_long(b, "temp", &temp);
        if (read_long(b, "voltage_max_design", &vmax) &&
            read_long(b, "voltage_max", &vmax) &&
            read_long(b, "constant_charge_voltage_max", &vmax))
            read_long(b, "constant_charge_voltage", &vmax);
        read_long(b, "time_to_full_now", &ttf);
    }
    if (pct < 0)
        pct = 100; /* no battery: report a full one on mains */
    if (pct > 100)
        pct = 100;

    int charging = !strcmp(status, "Charging");
    int isfull = !strcmp(status, "Full");
    int connected = s.connected || charging || isfull;

    /* Units: µV/µA/µAh by the ABI; some vendor drivers use mV/mAh. */
    long mv = uv > 100000 ? uv / 1000 : uv;
    long ma = labs(ua) > 20000 ? ua / 1000 : ua;
    long full_mah = full > 100000 ? full / 1000 : full;
    long design_mah = design > 100000 ? design / 1000 : design;
    long now_mah = now > 100000 ? now / 1000 : now;
    long vmax_mv = vmax > 100000 ? vmax / 1000 : vmax;
    /* Some drivers' design capacity is off by 10x (Titan 2 Elite reports
     * 403000 for a ~4000 mAh cell); fall back to the learned one. */
    if (design_mah < full_mah / 2)
        design_mah = full_mah;
    if (!now_mah && full_mah)
        now_mah = full_mah * pct / 100;

    st[S_CHARGER_STATE] = connected;
    st[S_CHARGER_TYPE] = connected ? (s.ctype ? s.ctype : 3) : 0;
    st[S_CHARGING_STATE] = charging;
    st[S_CHARGING_TYPE] = charging;
    if (charging) {
        long min = -1;
        if (ttf > 0)
            min = ttf / 60;
        else if (ma > 0 && full_mah > now_mah)
            min = (full_mah - now_mah) * 60 / ma;
        st[S_CHARGING_TIME] = min > 0 ? min : 0;
    }
    if (isfull || (connected && pct >= 100))
        st[S_BAT_STATE] = 3;
    else if (pct <= empty_pct)
        st[S_BAT_STATE] = 0;
    else if (pct <= low_pct)
        st[S_BAT_STATE] = 1;
    else
        st[S_BAT_STATE] = 2;
    st[S_BAT_TYPE] = 5;
    st[S_MAX_BARS] = 8;
    st[S_CUR_BARS] = pct ? (pct * 8 + 50) / 100 : 0;
    if (pct && !st[S_CUR_BARS])
        st[S_CUR_BARS] = 1;
    if (!connected && ma < 0) {
        long draw = -ma;
        long low_mah = full_mah * low_pct / 100;
        st[S_TIME_EMPTY] = now_mah * 60 / draw;
        st[S_TIME_LOW] = now_mah > low_mah ? (now_mah - low_mah) * 60 / draw : 0;
    }
    st[S_MAX_CAP] = design_mah;
    st[S_CUR_CAP] = now_mah;
    st[S_MAX_VOLT] = vmax_mv > 0 ? vmax_mv : 4400;
    st[S_CUR_VOLT] = mv;
    st[S_PCT] = pct;
    st[S_TEMP] = temp >= 0 ? (temp + 2731 + 5) / 10 : 0; /* 0.1 °C -> K */
    st[S_CURRENT] = (uint32_t)ma;
    st[S_LAST_FULL] = full_mah;
    if (!health[0] || !strcmp(health, "Unknown"))
        st[S_CONDITION] = 0xff;
    else
        st[S_CONDITION] = strcmp(health, "Good") ? 1 : 0;
}

/* ---- events ---------------------------------------------------------- */

static void write_events(void)
{
    /* In place (no O_TRUNC): clients read 16 bytes on IN_CLOSE_WRITE.
     * bmeipc_eopen() creates the file 0444 when it gets there first, so
     * make it writable again like the real bme does. */
    chmod(EVT_PATH, 0644);
    int fd = open(EVT_PATH, O_RDWR | O_CREAT, 0644);
    if (fd < 0) {
        logm(0, "%s: %s", EVT_PATH, strerror(errno));
        return;
    }
    fchmod(fd, 0644);
    if (pwrite(fd, ev_count, sizeof ev_count, 0) != sizeof ev_count)
        logm(0, "%s: short write", EVT_PATH);
    close(fd);
}

static void refresh(int force_event)
{
    uint32_t st[S_WORDS];
    unsigned mask = 0;

    compute_stat(st);
    if (st[S_CHARGER_STATE] != stat_now[S_CHARGER_STATE] ||
        st[S_CHARGER_TYPE] != stat_now[S_CHARGER_TYPE])
        mask |= 1u << EV_CHARGER;
    if (st[S_CHARGING_STATE] != stat_now[S_CHARGING_STATE])
        mask |= 1u << EV_CHARGE;
    if (st[S_BAT_STATE] != stat_now[S_BAT_STATE] ||
        st[S_CUR_BARS] != stat_now[S_CUR_BARS] ||
        st[S_PCT] != stat_now[S_PCT] ||
        st[S_CONDITION] != stat_now[S_CONDITION])
        mask |= 1u << EV_BATMON;
    memcpy(stat_now, st, sizeof st);
    if (force_event)
        mask |= 1u << EV_BATMON;
    if (!mask)
        return;
    for (int i = 0; i < 4; i++)
        if (mask & (1u << i))
            ev_count[i]++;
    logm(1, "%s%s%s pct=%u bars=%u state=%u charger=%u/%u charging=%u",
         mask & 1u << EV_CHARGE ? "[charge]" : "",
         mask & 1u << EV_CHARGER ? "[charger]" : "",
         mask & 1u << EV_BATMON ? "[batmon]" : "",
         st[S_PCT], st[S_CUR_BARS], st[S_BAT_STATE], st[S_CHARGER_STATE],
         st[S_CHARGER_TYPE], st[S_CHARGING_STATE]);
    write_events();
}

/* ---- IPC ------------------------------------------------------------- */

struct client {
    int fd;
    int authed;
};
static struct client clients[MAX_CLIENTS];

static int send_frame(int fd, const void *data, int32_t len)
{
    uint32_t hdr[2] = { MAGIC, (uint32_t)len };
    struct iovec iov[2] = { { hdr, sizeof hdr }, { (void *)data, (size_t)len } };
    struct msghdr mh = { .msg_iov = iov, .msg_iovlen = 2 };
    ssize_t n = sendmsg(fd, &mh, MSG_NOSIGNAL);
    return n == (ssize_t)(sizeof hdr + len) ? 0 : -1;
}

/* Same as the real server's bmeipc_reply(): a status-only reply carries 0 or
 * a negative error; with a body, the status is its length. */
static int reply(int fd, int32_t status, const void *body, int32_t len)
{
    int32_t st = body && len > 0 ? len : (status < 0 ? status : 0);
    if (send_frame(fd, &st, sizeof st))
        return -1;
    return body && len > 0 ? send_frame(fd, body, len) : 0;
}

static int recv_all(int fd, void *buf, size_t n)
{
    size_t got = 0;
    while (got < n) {
        ssize_t r = recv(fd, (char *)buf + got, n - got, MSG_WAITALL);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return -1;
        got += r;
    }
    return 0;
}

static uint32_t remaining_minutes(unsigned avg_ma)
{
    if (!avg_ma || !stat_now[S_CUR_CAP])
        return stat_now[S_TIME_EMPTY];
    return stat_now[S_CUR_CAP] * 60 / avg_ma;
}

static int handle_request(struct client *c, const uint8_t *msg, int32_t len)
{
    uint16_t type, sub;

    if (!c->authed) {
        if (len != 8 || memcmp(msg, COOKIE, 8)) {
            logm(1, "fd %d: bad cookie", c->fd);
            return -1;
        }
        c->authed = 1;
        return send_frame(c->fd, "\n", 1);
    }
    if (len < 4)
        return reply(c->fd, -1, NULL, 0);
    memcpy(&type, msg, 2);
    memcpy(&sub, msg + 2, 2);
    logm(2, "fd %d: request type=0x%x subtype=%u len=%d", c->fd, type, sub, len);

    switch (type) {
    case 0x8003: /* BME_SYSMSG_GETSTAT */
        refresh(0);
        return reply(c->fd, 0, stat_now, sizeof stat_now);
    case 0x8000: {
        uint32_t r[2] = { 0, (uint32_t)getpid() };
        return reply(c->fd, 0, r, sizeof r);
    }
    case 0x3f: { /* usetime: { u32 type; u16 avg current mA } -> word 2 */
        uint32_t r[4] = { 0 };
        uint16_t avg = 0;
        if (len >= 6)
            memcpy(&avg, msg + 4, 2);
        r[2] = remaining_minutes(avg) * 60; /* QmBattery wants seconds */
        return reply(c->fd, 0, r, sizeof r);
    }
    case 0x32: /* current measurement start/stop: not available, but OK */
        return reply(c->fd, 0, NULL, 0);
    default:
        logm(1, "fd %d: unhandled request type=0x%x subtype=%u", c->fd, type, sub);
        return reply(c->fd, -1, NULL, 0);
    }
}

static int client_readable(struct client *c)
{
    uint32_t hdr[2];
    uint8_t msg[MAX_MSG];

    if (recv_all(c->fd, hdr, sizeof hdr))
        return -1;
    if (hdr[0] != MAGIC || (int32_t)hdr[1] < 0 || hdr[1] > MAX_MSG) {
        logm(1, "fd %d: bad frame (magic=0x%x len=%d)", c->fd, hdr[0], (int)hdr[1]);
        return -1;
    }
    if (hdr[1] && recv_all(c->fd, msg, hdr[1]))
        return -1;
    return handle_request(c, msg, hdr[1]);
}

static int server_socket(void)
{
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return -1;
    snprintf(a.sun_path, sizeof a.sun_path, "%s", SRV_PATH);
    unlink(SRV_PATH);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) || listen(fd, 16)) {
        close(fd);
        return -1;
    }
    chmod(SRV_PATH, 0666);
    return fd;
}

static int uevent_socket(void)
{
    struct sockaddr_nl a = { .nl_family = AF_NETLINK, .nl_groups = 1 };
    int fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK,
                    NETLINK_KOBJECT_UEVENT);
    if (fd < 0)
        return -1;
    if (bind(fd, (struct sockaddr *)&a, sizeof a)) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Any power_supply uevent means "something changed": re-read everything. */
static int uevent_is_power_supply(int fd)
{
    char buf[4096];
    int hit = 0;
    ssize_t n;
    while ((n = recv(fd, buf, sizeof buf - 1, 0)) > 0) {
        buf[n] = 0;
        for (char *p = buf; p < buf + n; p += strlen(p) + 1)
            if (!strcmp(p, "SUBSYSTEM=power_supply"))
                hit = 1;
    }
    return hit;
}

static void print_stat(void)
{
    static const char *chs[] = { "DISCONNECTED", "CONNECTED" };
    static const char *cht[] = { "NONE", "USB100MA", "USB500MA", "USBWALL", "DYNAMO", "USB900MA" };
    static const char *cgs[] = { "STOPPED", "STARTED", "SPECIAL" };
    static const char *bst[] = { "EMPTY", "LOW", "OK", "FULL" };
    const uint32_t *s = stat_now;
    printf("++ BME stat (bme-shim, %s)\n", sysfs);
    printf("   charger state:         %s\n", chs[s[1] & 1]);
    printf("   charger type:          %s\n", s[2] < 6 ? cht[s[2]] : "ERROR");
    printf("   charging state:        %s\n", s[3] < 3 ? cgs[s[3]] : "ERROR");
    printf("   charging time:         %d\n", (int)s[5]);
    printf("   battery state:         %s\n", s[6] < 4 ? bst[s[6]] : "ERROR");
    printf("   battery temperature:   %.2f\n", (int)s[17] - 273.15);
    printf("   battery max. level:    %d\n", (int)s[8]);
    printf("   battery cur. level:    %d\n", (int)s[9]);
    printf("   battery pct. level:    %d\n", (int)s[16]);
    printf("   battery max. capacity: %d\n", (int)s[12]);
    printf("   battery cur. capacity: %d\n", (int)s[13]);
    printf("   battery last full cap: %d\n", (int)s[20]);
    printf("   battery max. voltage:  %d\n", (int)s[14]);
    printf("   battery cur. voltage:  %d\n", (int)s[15]);
    printf("   battery current:       %d\n", (int)s[18]);
    printf("   time until low (min):  %d\n", (int)s[11]);
    printf("   battery condition:     %s\n",
           s[22] == 0 ? "GOOD" : s[22] == 1 ? "POOR" : "UNKNOWN");
}

static void on_signal(int sig)
{
    (void)sig;
    quit = 1;
}

int main(int argc, char **argv)
{
    int opt, print_only = 0;
    while ((opt = getopt(argc, argv, "pvi:s:l:e:f")) != -1) {
        switch (opt) {
        case 'p': print_only = 1; break;
        case 'v': verbose++; break;
        case 'i': interval = atoi(optarg); break;
        case 's': sysfs = optarg; break;
        case 'l': low_pct = atoi(optarg); break;
        case 'e': empty_pct = atoi(optarg); break;
        case 'f': break; /* foreground; we never daemonize */
        default:
            fprintf(stderr, "usage: %s [-p] [-v] [-i sec] [-s sysfs] [-l low%%] [-e empty%%]\n", argv[0]);
            return 2;
        }
    }
    if (interval < 1)
        interval = 30;
    compute_stat(stat_now);
    if (print_only) {
        print_stat();
        return 0;
    }

    struct sigaction sa = { .sa_handler = on_signal };
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    int srv = server_socket();
    if (srv < 0) {
        logm(0, "%s: %s", SRV_PATH, strerror(errno));
        return 1;
    }
    int uev = uevent_socket();
    if (uev < 0)
        logm(0, "no uevents (%s), polling every %d s only", strerror(errno), interval);
    write_events();
    logm(0, "serving %s from %s (pct=%u, charger=%u)", SRV_PATH, sysfs,
         stat_now[S_PCT], stat_now[S_CHARGER_STATE]);

    for (int i = 0; i < MAX_CLIENTS; i++)
        clients[i].fd = -1;
    time_t next = time(NULL) + interval;

    while (!quit) {
        struct pollfd p[MAX_CLIENTS + 2];
        int map[MAX_CLIENTS + 2], n = 0;
        p[n] = (struct pollfd){ srv, POLLIN, 0 }; map[n++] = -1;
        if (uev >= 0) {
            p[n] = (struct pollfd){ uev, POLLIN, 0 };
            map[n++] = -2;
        }
        for (int i = 0; i < MAX_CLIENTS; i++)
            if (clients[i].fd >= 0) {
                p[n] = (struct pollfd){ clients[i].fd, POLLIN, 0 };
                map[n++] = i;
            }
        int left = (int)(next - time(NULL));
        int r = poll(p, n, left > 0 ? left * 1000 : 0);
        if (r < 0 && errno != EINTR)
            break;
        if (time(NULL) >= next) {
            refresh(0);
            next = time(NULL) + interval;
        }
        for (int k = 0; r > 0 && k < n; k++) {
            if (!p[k].revents)
                continue;
            if (map[k] == -1) {
                int fd = accept4(srv, NULL, NULL, SOCK_CLOEXEC);
                int i;
                if (fd < 0)
                    continue;
                for (i = 0; i < MAX_CLIENTS && clients[i].fd >= 0; i++)
                    ;
                if (i == MAX_CLIENTS) {
                    logm(0, "too many clients");
                    close(fd);
                    continue;
                }
                clients[i] = (struct client){ fd, 0 };
                logm(2, "fd %d: connected", fd);
            } else if (map[k] == -2) {
                if (uevent_is_power_supply(uev)) {
                    logm(2, "power_supply uevent");
                    refresh(0);
                }
            } else {
                struct client *c = &clients[map[k]];
                if (client_readable(c)) {
                    logm(2, "fd %d: closed", c->fd);
                    close(c->fd);
                    c->fd = -1;
                }
            }
        }
    }
    unlink(SRV_PATH);
    return 0;
}
