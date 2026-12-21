// SPDX-License-Identifier: MIT
/*
 * sv1-touchpad - circular ("ring") scrolling for the round Panasonic
 *                Let's Note touchpad on Linux, with configurable
 *                sensitivity.
 *
 * How it works
 * ------------
 * The daemon grabs the real touchpad (evdev, EVIOCGRAB) and mirrors every
 * event unmodified to a virtual touchpad created through uinput. The virtual
 * device uses the same name, vendor and product id as the real one, so all
 * existing KDE touchpad settings (pointer speed, tap to click, natural
 * scrolling, ...) apply to it unchanged. Only the single finger case is
 * rewritten:
 *
 *   - the finger is in the outer ring of the round pad and keeps moving
 *     around the centre  ->  one REL_WHEEL notch per configurable number
 *     of degrees, emitted through a second (wheel only) virtual device
 *   - while the ring gesture is active the finger position is frozen, so
 *     the cursor does not wander off
 *
 * Everything else (tap-to-click, two finger scrolling, three/four finger
 * gestures, palm rejection, pointer acceleration, ...) is handled by
 * libinput/KWin on the virtual touchpad exactly as before.
 *
 * Configuration file (KConfig/INI syntax, reloaded while running):
 *   ~/.config/sv1touchpadrc
 *
 *   [General]
 *   Enabled=true          ring scrolling on/off
 *   Sensitivity=55        0..100, higher = more sensitive
 *   RingInner=55          inner radius of the ring in % of the pad radius
 *   Invert=false          swap scroll direction
 *   TwoFingerScroll=false disable native two finger scrolling / gestures
 *   Device=Synaptics TM3562-003
 *   Debug=false
 */

#define _GNU_SOURCE

#include "sv1-settings.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifndef UI_ABS_SETUP
#define UI_ABS_SETUP _IOW(UINPUT_IOCTL_BASE, 4, struct uinput_abs_setup)
#endif
#ifndef UI_DEV_SETUP
#define UI_DEV_SETUP _IOW(UINPUT_IOCTL_BASE, 3, struct uinput_setup)
#endif

#define VIRT_SCROLL_NAME "SV1 Circular Scroll"

#define MAX_SLOTS 64
#define FRAME_MAX 1024

/* libinput's default tap movement threshold is 1.5 mm, use 3 mm so a ring
 * gesture can never be mistaken for a tap. */
#define TAP_GUARD_MM 3.0

/* A deliberate ring gesture: sustained, curved movement over a meaningful
 * arc. A 5 degree trigger made ordinary pointer movement engage the ring
 * and freeze the cursor, so require a real arc instead. */
#define ENGAGE_DEGREES 35.0
#define ENGAGE_FRAMES 5
#define ENGAGE_MS 120
#define ENGAGE_CIRCULARITY 0.8
#define MIN_FRAME_ANGLE 0.006 /* rad, filters sensor noise */

#define BITS_PER_LONG (8 * sizeof(unsigned long))
#define NBITS(x) ((((x) - 1) / BITS_PER_LONG) + 1)

static inline int bit_is_set(const unsigned long *arr, int bit)
{
    return !!(arr[bit / BITS_PER_LONG] & (1UL << (bit % BITS_PER_LONG)));
}

struct axis_info {
    bool used;
    struct input_absinfo info;
};

struct device_caps {
    unsigned long ev[NBITS(EV_MAX)];
    unsigned long key[NBITS(KEY_MAX)];
    unsigned long abs[NBITS(ABS_MAX)];
    unsigned long prop[NBITS(INPUT_PROP_MAX)];
    struct axis_info axes[ABS_CNT];
    char name[256];
    struct input_id id;
};

struct config {
    bool enabled;
    int sensitivity; /* 0..100, 100 = most sensitive */
    int ring_inner;  /* 30..95 % of pad radius */
    bool invert;
    bool two_finger_scroll;
    char device[128];
    bool debug;
};

struct geom {
    double cx, cy;
    double hx, hy;
    double res_x, res_y;
};

struct finger {
    bool active;
    bool fresh; /* touch just started, first position not seen by libinput yet */
    int tracking;
    int x, y;
    /* motion that was withheld from libinput while the finger position was
     * frozen; it is subtracted from later positions so the pointer never
     * jumps when the freeze ends */
    int skip_x, skip_y;
    int pressure, touch_major, touch_minor, orientation;
};

struct ring {
    bool engaged;
    int slot;
    int tracking;
    double acc;   /* accumulated angle, radians */
    double path;  /* accumulated tangential travel (normalised radius) */
    int frames;   /* consecutive ring-like frames */
    int64_t first_ms;
    double prev_angle;
    double prev_radius;
    bool have_prev;
    int64_t prev_ms;
    int64_t down_ms;
};

struct event_item {
    struct input_event ev;
    int slot;
};

struct state {
    struct config cfg;
    struct geom geom;
    struct device_caps caps;

    int dev_fd;
    int ui_tp_fd;
    int ui_scroll_fd;

    int cur_slot;
    struct finger fingers[MAX_SLOTS];
    int active_count;

    struct ring ring;

    struct event_item frame[FRAME_MAX];
    int frame_len;
    int64_t frame_ms;
    bool dry_run;

    char config_path[PATH_MAX];
    char status_path[PATH_MAX - 8];
    char dev_path[PATH_MAX];
    bool paused;
    int64_t last_access_check;
    int config_ifd; /* inotify, -1 when unavailable */
    int config_wd;
    bool reload_requested;
};

static struct state g;
static volatile sig_atomic_t g_quit;

/* event sink used by --test-filter instead of the real uinput device */
struct evlog {
    struct input_event ev[8192];
    int len;
};
static struct evlog g_evlog;

static void frame_flush(void);
static void ring_reset(struct ring *r);

static void logmsg(const char *level, const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "sv1-touchpad: %s: ", level);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    fflush(stderr);
}

#define LOGI(...) logmsg("info", __VA_ARGS__)
#define LOGW(...) logmsg("warning", __VA_ARGS__)
#define LOGE(...) logmsg("error", __VA_ARGS__)
#define LOGD(...)                                                                                  \
    do {                                                                                           \
        if (g.cfg.debug)                                                                           \
            logmsg("debug", __VA_ARGS__);                                                          \
    } while (0)

static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int64_t ev_ms(const struct input_event *ev)
{
    if (ev->time.tv_sec == 0 && ev->time.tv_usec == 0)
        return now_ms();
    return (int64_t)ev->time.tv_sec * 1000 + ev->time.tv_usec / 1000;
}

static void on_signal(int sig)
{
    if (sig == SIGHUP) {
        g.reload_requested = true;
        return;
    }
    g_quit = 1;
}

/* ------------------------------------------------------------------ */
/* configuration                                                      */
/* ------------------------------------------------------------------ */

static const char *setting_default(enum sv1_setting_id id)
{
    const struct sv1_setting_def *def = sv1_setting_by_id(id);
    return def ? def->def : "";
}

static void config_defaults(struct config *c)
{
    c->enabled = !strcmp(setting_default(SV1_SETTING_TOUCHPAD_ENABLED), "true");
    c->sensitivity = atoi(setting_default(SV1_SETTING_TOUCHPAD_SENSITIVITY));
    c->ring_inner = atoi(setting_default(SV1_SETTING_TOUCHPAD_RING_INNER));
    c->invert = !strcmp(setting_default(SV1_SETTING_TOUCHPAD_INVERT), "true");
    c->two_finger_scroll = !strcmp(setting_default(SV1_SETTING_TOUCHPAD_TWO_FINGER_SCROLL), "true");
    snprintf(c->device, sizeof(c->device), "%s", setting_default(SV1_SETTING_TOUCHPAD_DEVICE));
    c->debug = !strcmp(setting_default(SV1_SETTING_TOUCHPAD_DEBUG), "true");
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    char *end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
        *--end = '\0';
    return s;
}

static void config_apply(struct config *c, const struct sv1_setting_def *def,
                         const char *val)
{
    char *norm = sv1_setting_clamp(def, val);
    if (!norm)
        return;
    switch (def->id) {
    case SV1_SETTING_TOUCHPAD_ENABLED:
        c->enabled = !strcmp(norm, "true");
        break;
    case SV1_SETTING_TOUCHPAD_SENSITIVITY:
        c->sensitivity = atoi(norm);
        break;
    case SV1_SETTING_TOUCHPAD_RING_INNER:
        c->ring_inner = atoi(norm);
        break;
    case SV1_SETTING_TOUCHPAD_INVERT:
        c->invert = !strcmp(norm, "true");
        break;
    case SV1_SETTING_TOUCHPAD_TWO_FINGER_SCROLL:
        c->two_finger_scroll = !strcmp(norm, "true");
        break;
    case SV1_SETTING_TOUCHPAD_DEVICE:
        snprintf(c->device, sizeof(c->device), "%s", norm);
        break;
    case SV1_SETTING_TOUCHPAD_DEBUG:
        c->debug = !strcmp(norm, "true");
        break;
    default:
        break;
    }
    free(norm);
}

static void config_load(struct config *c, const char *path)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return;
    FILE *f = fdopen(fd, "re");
    if (!f) {
        close(fd);
        return;
    }

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char *s = trim(line);
        if (!*s || *s == '#' || *s == ';' || *s == '[')
            continue;
        char *eq = strchr(s, '=');
        if (!eq)
            continue;
        *eq = '\0';
        char *key = trim(s);
        char *val = trim(eq + 1);

        for (int i = 0; i < SV1_SETTING_COUNT; i++) {
            const struct sv1_setting_def *def = sv1_setting_by_id((enum sv1_setting_id)i);
            if (def->file != SV1_CONFIG_TOUCHPAD)
                continue;
            if (!strcasecmp(key, def->key)) {
                config_apply(c, def, val);
                break;
            }
        }
    }
    fclose(f);
}

static void config_path_init(void)
{
    char *path = sv1_config_path(SV1_CONFIG_TOUCHPAD);
    if (path)
        snprintf(g.config_path, sizeof(g.config_path), "%s", path);
    else
        snprintf(g.config_path, sizeof(g.config_path), "/tmp/sv1touchpadrc");
    free(path);

    const char *rt = getenv("XDG_RUNTIME_DIR");
    const char *home = getenv("HOME");
    if (rt && *rt)
        snprintf(g.status_path, sizeof(g.status_path), "%s/sv1-touchpad", rt);
    else if (home && *home)
        snprintf(g.status_path, sizeof(g.status_path), "%s/.cache/sv1-touchpad", home);
    else
        snprintf(g.status_path, sizeof(g.status_path), "/tmp/sv1-touchpad-%d", (int)getuid());
    mkdir(g.status_path, 0700);
}

static void write_status(const char *fmt, ...)
{
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/status", g.status_path);
    FILE *f = fopen(path, "we");
    if (!f)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void remove_status(void)
{
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/status", g.status_path);
    unlink(path);
}

/* ------------------------------------------------------------------ */
/* session / permission tracking                                      */
/* ------------------------------------------------------------------ */

/*
 * The touchpad node is made accessible to the logged in user through a
 * udev "uaccess" rule, i.e. the ACL follows the active session. When the
 * session becomes inactive (fast user switching) the ACL disappears; we
 * then have to release the device, otherwise the other session would get
 * a dead touchpad.
 */
static void check_access(void)
{
    int64_t now = now_ms();
    if (now - g.last_access_check < 2000)
        return;
    g.last_access_check = now;

    int fd = open(g.dev_path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        close(fd);
        if (g.paused) {
            if (ioctl(g.dev_fd, EVIOCGRAB, 1) == 0) {
                g.paused = false;
                g.frame_len = 0;
                ring_reset(&g.ring);
                memset(g.fingers, 0, sizeof(g.fingers));
                g.active_count = 0;
                LOGI("session active again, touchpad grabbed");
                write_status("running: %s", g.caps.name);
            }
        }
        return;
    }

    if ((errno == EACCES || errno == EPERM) && !g.paused) {
        ioctl(g.dev_fd, EVIOCGRAB, 0);
        g.paused = true;
        g.frame_len = 0;
        LOGI("session is not active, touchpad released");
        write_status("paused: session is not active");
    }
}

/* Config changes arrive as inotify events; the daemon never stats the file on
 * a timer.  The directory is watched because editors and KConfig replace the
 * file (rename) instead of writing it in place. */
static int config_watch_init(void)
{
    g.config_ifd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (g.config_ifd < 0) {
        LOGW("inotify_init1: %s (reload only on SIGHUP)", strerror(errno));
        return -1;
    }

    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", g.config_path);
    char *slash = strrchr(dir, '/');
    if (slash)
        *slash = '\0';
    else
        snprintf(dir, sizeof(dir), ".");

    g.config_wd = inotify_add_watch(g.config_ifd, dir, IN_CLOSE_WRITE | IN_MOVED_TO);
    if (g.config_wd < 0) {
        LOGW("inotify_add_watch %s: %s (reload only on SIGHUP)", dir, strerror(errno));
        close(g.config_ifd);
        g.config_ifd = -1;
        return -1;
    }
    return 0;
}

static void config_watch_drain(void)
{
    if (g.config_ifd < 0)
        return;

    const char *base = strrchr(g.config_path, '/');
    base = base ? base + 1 : g.config_path;

    char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    for (;;) {
        ssize_t len = read(g.config_ifd, buf, sizeof(buf));
        if (len <= 0)
            break;
        for (char *ptr = buf; ptr < buf + len;) {
            const struct inotify_event *ev = (const struct inotify_event *)ptr;
            if ((ev->mask & (IN_CLOSE_WRITE | IN_MOVED_TO)) && ev->len &&
                !strcmp(ev->name, base))
                g.reload_requested = true;
            ptr += sizeof(*ev) + ev->len;
        }
    }
}

static void maybe_reload_config(void)
{
    config_watch_drain();
    if (!g.reload_requested)
        return;
    g.reload_requested = false;

    struct config fresh;
    config_defaults(&fresh);
    config_load(&fresh, g.config_path);

    if (strcmp(fresh.device, g.cfg.device) != 0)
        LOGW("device name changed in config, restart the service to apply it");

    g.cfg.enabled = fresh.enabled;
    g.cfg.sensitivity = fresh.sensitivity;
    g.cfg.ring_inner = fresh.ring_inner;
    g.cfg.invert = fresh.invert;
    g.cfg.two_finger_scroll = fresh.two_finger_scroll;
    g.cfg.debug = fresh.debug;
    LOGI("configuration reloaded (enabled=%d sensitivity=%d ring_inner=%d invert=%d two_finger=%d)",
         g.cfg.enabled, g.cfg.sensitivity, g.cfg.ring_inner, g.cfg.invert,
         g.cfg.two_finger_scroll);
}

/* ------------------------------------------------------------------ */
/* device discovery                                                   */
/* ------------------------------------------------------------------ */

static bool read_file(const char *path, char *buf, size_t len)
{
    FILE *f = fopen(path, "re");
    if (!f)
        return false;
    size_t n = fread(buf, 1, len - 1, f);
    fclose(f);
    buf[n] = '\0';
    return true;
}

static bool devnode_matches(const char *event, const char *want)
{
    char path[PATH_MAX];
    char name[256];
    snprintf(path, sizeof(path), "/sys/class/input/%s/device/name", event);
    if (!read_file(path, name, sizeof(name)))
        return false;
    char *nl = strchr(name, '\n');
    if (nl)
        *nl = '\0';
    return strcasestr(name, want) != NULL;
}

static bool devnode_is_virtual(const char *event)
{
    char link[PATH_MAX];
    char resolved[PATH_MAX];
    snprintf(link, sizeof(link), "/sys/class/input/%s/device", event);
    if (!realpath(link, resolved))
        return false;
    return strstr(resolved, "/devices/virtual/input/") != NULL;
}

static int find_device(const char *want, char *out, size_t outlen)
{
    DIR *d = opendir("/sys/class/input");
    if (!d)
        return -1;
    int found = 0;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (strncmp(de->d_name, "event", 5) != 0)
            continue;
        if (devnode_is_virtual(de->d_name))
            continue; /* our own uinput device */
        if (!devnode_matches(de->d_name, want))
            continue;
        snprintf(out, outlen, "/dev/input/%s", de->d_name);
        found = 1;
        break;
    }
    closedir(d);
    return found;
}

static void list_devices(void)
{
    DIR *d = opendir("/sys/class/input");
    if (!d) {
        LOGE("cannot open /sys/class/input: %s", strerror(errno));
        return;
    }
    struct dirent *de;
    while ((de = readdir(d))) {
        if (strncmp(de->d_name, "event", 5) != 0)
            continue;
        char path[PATH_MAX];
        char name[256];
        snprintf(path, sizeof(path), "/sys/class/input/%s/device/name", de->d_name);
        if (!read_file(path, name, sizeof(name)))
            continue;
        char *nl = strchr(name, '\n');
        if (nl)
            *nl = '\0';
        printf("/dev/input/%-10s %s\n", de->d_name, name);
    }
    closedir(d);
}

static int read_caps(int fd, struct device_caps *caps)
{
    memset(caps, 0, sizeof(*caps));

    if (ioctl(fd, EVIOCGNAME(sizeof(caps->name)), caps->name) < 0)
        return -1;
    if (ioctl(fd, EVIOCGID, &caps->id) < 0)
        return -1;
    if (ioctl(fd, EVIOCGBIT(0, sizeof(caps->ev)), caps->ev) < 0)
        return -1;
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(caps->key)), caps->key) < 0)
        return -1;
    if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(caps->abs)), caps->abs) < 0)
        return -1;
    ioctl(fd, EVIOCGPROP(sizeof(caps->prop)), caps->prop);

    for (int code = 0; code < ABS_CNT; code++) {
        if (!bit_is_set(caps->abs, code))
            continue;
        struct input_absinfo info;
        if (ioctl(fd, EVIOCGABS(code), &info) < 0)
            continue;
        if (info.maximum <= info.minimum)
            continue;
        caps->axes[code].used = true;
        caps->axes[code].info = info;
    }
    return 0;
}

static void probe(const char *path)
{
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        LOGE("cannot open %s: %s", path, strerror(errno));
        return;
    }
    struct device_caps caps;
    if (read_caps(fd, &caps) < 0) {
        LOGE("cannot read capabilities: %s", strerror(errno));
        close(fd);
        return;
    }
    printf("device: %s\n", path);
    printf("name:   %s\n", caps.name);
    printf("id:     bus=%04x vendor=%04x product=%04x version=%04x\n", caps.id.bustype,
           caps.id.vendor, caps.id.product, caps.id.version);
    printf("props: ");
    for (int i = 0; i < INPUT_PROP_MAX; i++)
        if (bit_is_set(caps.prop, i))
            printf("%d ", i);
    printf("\naxes:\n");
    for (int code = 0; code < ABS_CNT; code++) {
        if (!caps.axes[code].used)
            continue;
        const struct input_absinfo *ai = &caps.axes[code].info;
        printf("  abs %-3d min=%-6d max=%-6d res=%-4d\n", code, ai->minimum, ai->maximum,
               ai->resolution);
    }
    close(fd);
}

/* ------------------------------------------------------------------ */
/* uinput                                                             */
/* ------------------------------------------------------------------ */

static int open_uinput(void)
{
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        LOGE("cannot open /dev/uinput: %s", strerror(errno));
    return fd;
}

static int create_touchpad_uinput(const struct device_caps *caps)
{
    int fd = open_uinput();
    if (fd < 0)
        return -1;

    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_EVBIT, EV_ABS);
    ioctl(fd, UI_SET_EVBIT, EV_MSC);
    if (bit_is_set(caps->ev, EV_SW))
        ioctl(fd, UI_SET_EVBIT, EV_SW);

    for (int code = 0; code < KEY_CNT; code++) {
        if (!bit_is_set(caps->key, code))
            continue;
        if (ioctl(fd, UI_SET_KEYBIT, code) < 0)
            LOGW("UI_SET_KEYBIT(%d) failed: %s", code, strerror(errno));
    }

    for (int code = 0; code < ABS_CNT; code++) {
        if (!caps->axes[code].used)
            continue;
        struct uinput_abs_setup setup;
        memset(&setup, 0, sizeof(setup));
        setup.code = (uint16_t)code;
        setup.absinfo = caps->axes[code].info;
        if (ioctl(fd, UI_ABS_SETUP, &setup) < 0) {
            LOGW("UI_ABS_SETUP(%d) failed: %s", code, strerror(errno));
            continue;
        }
        ioctl(fd, UI_SET_ABSBIT, code);
    }

    for (int i = 0; i < INPUT_PROP_MAX; i++) {
        if (!bit_is_set(caps->prop, i))
            continue;
        ioctl(fd, UI_SET_PROPBIT, i);
    }

    struct uinput_setup setup;
    memset(&setup, 0, sizeof(setup));
    setup.id.bustype = caps->id.bustype;
    setup.id.vendor = caps->id.vendor;
    setup.id.product = caps->id.product;
    setup.id.version = caps->id.version;
    size_t nlen = strnlen(caps->name, sizeof(setup.name) - 1);
    memcpy(setup.name, caps->name, nlen);
    setup.name[nlen] = '\0';
    if (ioctl(fd, UI_DEV_SETUP, &setup) < 0) {
        LOGE("UI_DEV_SETUP failed: %s", strerror(errno));
        close(fd);
        return -1;
    }
    if (ioctl(fd, UI_DEV_CREATE) < 0) {
        LOGE("UI_DEV_CREATE failed: %s", strerror(errno));
        close(fd);
        return -1;
    }
    return fd;
}

static int create_scroll_uinput(void)
{
    int fd = open_uinput();
    if (fd < 0)
        return -1;

    ioctl(fd, UI_SET_EVBIT, EV_REL);
    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_RELBIT, REL_X);
    ioctl(fd, UI_SET_RELBIT, REL_Y);
    ioctl(fd, UI_SET_RELBIT, REL_WHEEL);
    ioctl(fd, UI_SET_RELBIT, REL_HWHEEL);
    /* udev/libinput only classify the device as a pointer when it has
     * buttons; they are never pressed, but without them the wheel events
     * would be discarded */
    ioctl(fd, UI_SET_KEYBIT, BTN_LEFT);
    ioctl(fd, UI_SET_KEYBIT, BTN_RIGHT);
    ioctl(fd, UI_SET_KEYBIT, BTN_MIDDLE);

    struct uinput_setup setup;
    memset(&setup, 0, sizeof(setup));
    setup.id.bustype = BUS_VIRTUAL;
    setup.id.vendor = 0x1d6b;
    setup.id.product = 0x0001;
    setup.id.version = 1;
    snprintf(setup.name, UINPUT_MAX_NAME_SIZE, "%s", VIRT_SCROLL_NAME);
    if (ioctl(fd, UI_DEV_SETUP, &setup) < 0) {
        LOGE("scroll UI_DEV_SETUP failed: %s", strerror(errno));
        close(fd);
        return -1;
    }
    if (ioctl(fd, UI_DEV_CREATE) < 0) {
        LOGE("scroll UI_DEV_CREATE failed: %s", strerror(errno));
        close(fd);
        return -1;
    }
    return fd;
}

static void destroy_uinput(int fd)
{
    if (fd >= 0) {
        ioctl(fd, UI_DEV_DESTROY);
        close(fd);
    }
}

static void emit_wheel(int notches)
{
    if (g.ui_scroll_fd < 0 || notches == 0)
        return;

    struct input_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_REL;
    ev.code = REL_WHEEL;
    ev.value = notches;
    if (write(g.ui_scroll_fd, &ev, sizeof(ev)) < 0)
        return;
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_SYN;
    ev.code = SYN_REPORT;
    write(g.ui_scroll_fd, &ev, sizeof(ev));
    LOGD("scroll %+d", notches);
}

/* ------------------------------------------------------------------ */
/* ring detection                                                     */
/* ------------------------------------------------------------------ */

static void ring_reset(struct ring *r)
{
    memset(r, 0, sizeof(*r));
    r->slot = -1;
    r->tracking = -1;
}

static double wrap_pi(double a)
{
    while (a > M_PI)
        a -= 2.0 * M_PI;
    while (a < -M_PI)
        a += 2.0 * M_PI;
    return a;
}

/* Feed one single-finger position; returns the number of notches to emit. */
static int ring_feed(struct ring *r, int slot, int tracking, int x, int y, int64_t ms,
                     const struct config *cfg, const struct geom *ge)
{
    if (slot != r->slot || tracking != r->tracking) {
        ring_reset(r);
        r->slot = slot;
        r->tracking = tracking;
        r->down_ms = ms;
    }

    double nx = ((double)x - ge->cx) / ge->hx;
    double ny = ((double)y - ge->cy) / ge->hy;
    double radius = hypot(nx, ny);
    double angle = atan2(ny, nx);
    double inner = (double)cfg->ring_inner / 100.0;
    double step = sv1_touchpad_degrees_per_notch(cfg->sensitivity) * M_PI / 180.0;

    if (!r->engaged) {
        if (radius < inner || radius > 1.35) {
            r->have_prev = false;
            r->acc = 0.0;
            r->path = 0.0;
            r->frames = 0;
            return 0;
        }
        if (!r->have_prev) {
            r->prev_angle = angle;
            r->prev_radius = radius;
            r->prev_ms = ms;
            r->have_prev = true;
            return 0;
        }

        int64_t dt = ms - r->prev_ms;
        double delta = wrap_pi(angle - r->prev_angle);
        double dr = radius - r->prev_radius;
        double tangential = radius * fabs(delta);

        /* only circular motion: small angular step, motion mostly tangential */
        bool circular = dt > 0 && dt < 120 && fabs(delta) > MIN_FRAME_ANGLE &&
                        fabs(delta) < 0.7 && fabs(dr) < 0.6 * tangential + 0.02;
        if (circular) {
            if (r->frames == 0)
                r->first_ms = ms;
            r->frames++;
            r->acc += delta;
            r->path += tangential;

            /* a real arc: long enough, curved enough, mostly tangential */
            if (r->frames >= ENGAGE_FRAMES && ms - r->first_ms >= ENGAGE_MS &&
                fabs(r->acc) >= ENGAGE_DEGREES * M_PI / 180.0 &&
                fabs(r->acc) >= ENGAGE_CIRCULARITY * r->path) {
                r->engaged = true;
                r->acc = 0.0; /* start counting scroll notches from here */
                LOGD("ring engaged (slot %d) after %d frames", slot, r->frames);
            }
        } else {
            r->acc = 0.0;
            r->path = 0.0;
            r->frames = 0;
        }
        r->prev_angle = angle;
        r->prev_radius = radius;
        r->prev_ms = ms;
        return 0;
    }

    int64_t dt = ms - r->prev_ms;
    if (dt > 0 && dt < 200) {
        double delta = wrap_pi(angle - r->prev_angle);
        double dr = radius - r->prev_radius;
        double tangential = radius * fabs(delta);
        /* keep it a circle, not a radial swipe */
        if (fabs(delta) > MIN_FRAME_ANGLE && fabs(delta) < 0.7 &&
            fabs(dr) < 0.6 * tangential + 0.02)
            r->acc += delta;
    }
    r->prev_angle = angle;
    r->prev_radius = radius;
    r->prev_ms = ms;

    int notches = 0;
    while (fabs(r->acc) >= step) {
        int dir = r->acc > 0 ? 1 : -1;
        /* clockwise (increasing angle, screen y down) scrolls down */
        int notch = dir > 0 ? -1 : 1;
        if (cfg->invert)
            notch = -notch;
        notches += notch;
        r->acc -= dir * step;
    }
    return notches;
}

/* ------------------------------------------------------------------ */
/* event forwarding                                                   */
/* ------------------------------------------------------------------ */

/*
 * Some gestures need the finger position to be frozen as far as libinput is
 * concerned: during ring scrolling (the pointer must not wander off) and
 * while exactly two fingers are down (two finger scrolling is disabled, but
 * the two finger tap for the right button must keep working).
 *
 * Positions are not simply dropped: the withheld movement is accumulated and
 * subtracted from later positions, so libinput resumes relative motion where
 * it left off instead of jumping when the freeze ends.
 */
static bool position_frozen(int slot)
{
    if (g.ring.engaged && slot == g.ring.slot)
        return true;
    if (!g.cfg.two_finger_scroll && g.active_count == 2)
        return true;
    return false;
}

static const char *ev_type_name(unsigned int type)
{
    switch (type) {
    case EV_SYN:
        return "SYN";
    case EV_KEY:
        return "KEY";
    case EV_REL:
        return "REL";
    case EV_ABS:
        return "ABS";
    case EV_MSC:
        return "MSC";
    case EV_SW:
        return "SW";
    default:
        return "EV?";
    }
}

static const char *ev_code_name(unsigned int type, unsigned int code)
{
    if (type == EV_ABS) {
        switch (code) {
        case ABS_X:
            return "ABS_X";
        case ABS_Y:
            return "ABS_Y";
        case ABS_MT_SLOT:
            return "MT_SLOT";
        case ABS_MT_TRACKING_ID:
            return "MT_TRACKING_ID";
        case ABS_MT_POSITION_X:
            return "MT_POSITION_X";
        case ABS_MT_POSITION_Y:
            return "MT_POSITION_Y";
        case ABS_MT_PRESSURE:
            return "MT_PRESSURE";
        case ABS_MT_TOUCH_MAJOR:
            return "MT_TOUCH_MAJOR";
        default:
            return "ABS?";
        }
    }
    if (type == EV_SYN)
        return code == SYN_REPORT ? "SYN_REPORT" : (code == SYN_DROPPED ? "SYN_DROPPED" : "SYN?");
    if (type == EV_KEY)
        return "KEY?";
    return "?";
}

static void frame_add(const struct input_event *ev, int slot)
{
    if (g.frame_len >= FRAME_MAX)
        frame_flush();
    struct event_item *item = &g.frame[g.frame_len++];
    item->ev = *ev;
    item->slot = slot;
}

static void frame_flush(void)
{
    for (int i = 0; i < g.frame_len; i++) {
        struct input_event *ev = &g.frame[i].ev;
        if (g.dry_run) {
            if (g_evlog.len < (int)(sizeof(g_evlog.ev) / sizeof(g_evlog.ev[0])))
                g_evlog.ev[g_evlog.len++] = *ev;
            continue;
        }
        if (write(g.ui_tp_fd, ev, sizeof(*ev)) < 0) {
            LOGW("write to uinput failed: %s", strerror(errno));
            break;
        }
    }
    for (int i = 0; i < MAX_SLOTS; i++)
        g.fingers[i].fresh = false;
    g.frame_len = 0;
}

static void add_guard_jump(int slot)
{
    struct finger *f = &g.fingers[slot];
    if (!f->active)
        return;

    double res_x = g.geom.res_x > 0 ? g.geom.res_x : (2.0 * g.geom.hx / 44.0);
    double res_y = g.geom.res_y > 0 ? g.geom.res_y : (2.0 * g.geom.hy / 44.0);
    int dx = (int)lround(TAP_GUARD_MM * res_x);
    int dy = (int)lround(TAP_GUARD_MM * res_y);
    if (dx < 1)
        dx = 1;
    if (dy < 1)
        dy = 1;

    struct input_event ev;
    /* make sure libinput applies the jump to the right slot */
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_ABS;
    ev.code = ABS_MT_SLOT;
    ev.value = slot;
    frame_add(&ev, slot);
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_ABS;
    ev.code = ABS_MT_POSITION_X;
    ev.value = f->x + dx;
    frame_add(&ev, slot);
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_ABS;
    ev.code = ABS_MT_POSITION_Y;
    ev.value = f->y + dy;
    frame_add(&ev, slot);
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_ABS;
    ev.code = ABS_X;
    ev.value = f->x + dx;
    frame_add(&ev, slot);
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_ABS;
    ev.code = ABS_Y;
    ev.value = f->y + dy;
    frame_add(&ev, slot);
    /* restore the slot of the event stream we interrupted */
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_ABS;
    ev.code = ABS_MT_SLOT;
    ev.value = g.cur_slot;
    frame_add(&ev, g.cur_slot);
    LOGD("tap guard jump (%d,%d)", dx, dy);
}

/* returns true when the event must not be forwarded */
static bool update_position(struct finger *f, struct input_event *ev)
{
    int *cur = ev->code == ABS_MT_POSITION_X ? &f->x : &f->y;
    int *skip = ev->code == ABS_MT_POSITION_X ? &f->skip_x : &f->skip_y;
    int delta = ev->value - *cur;
    *cur = ev->value;

    if (position_frozen(g.cur_slot) && !f->fresh) {
        *skip += delta;
        return true;
    }
    if (*skip) {
        const struct input_absinfo *ai = &g.caps.axes[ev->code].info;
        int v = ev->value - *skip;
        if (v < ai->minimum)
            v = ai->minimum;
        if (v > ai->maximum)
            v = ai->maximum;
        ev->value = v;
    }
    return false;
}

/* returns true when the event must not be forwarded */
static bool update_state(struct input_event *ev)
{
    if (ev->type != EV_ABS)
        return false;

    struct finger *f = &g.fingers[g.cur_slot];

    switch (ev->code) {
    case ABS_MT_SLOT:
        if (ev->value >= 0 && ev->value < MAX_SLOTS)
            g.cur_slot = ev->value;
        return false;
    case ABS_MT_TRACKING_ID: {
        if (ev->value >= 0) {
            if (!f->active) {
                f->active = true;
                g.active_count++;
            }
            f->tracking = ev->value;
            f->fresh = true;
            f->skip_x = 0;
            f->skip_y = 0;

            if (g.active_count == 1 && g.ring.tracking != ev->value) {
                ring_reset(&g.ring);
                g.ring.slot = g.cur_slot;
                g.ring.tracking = ev->value;
                g.ring.down_ms = ev_ms(ev);
            } else if (g.active_count >= 2 && g.ring.engaged) {
                /* second finger lands: end the ring gesture, the pointer
                 * stays where it was frozen */
                g.ring.engaged = false;
                ring_reset(&g.ring);
                LOGD("ring gesture cancelled, extra finger");
            }
            return false;
        }
        if (!f->active)
            return false;

        f->active = false;
        f->skip_x = 0;
        f->skip_y = 0;
        if (g.active_count > 0)
            g.active_count--;

        if (g.ring.engaged && g.ring.slot == g.cur_slot) {
            if (ev_ms(ev) - g.ring.down_ms < 300)
                add_guard_jump(g.cur_slot);
            g.ring.engaged = false;
            LOGD("ring disengaged on lift");
        }
        if (g.ring.slot == g.cur_slot)
            ring_reset(&g.ring);
        return false;
    }
    case ABS_MT_POSITION_X:
    case ABS_MT_POSITION_Y:
        return update_position(f, ev);
    case ABS_MT_PRESSURE:
        f->pressure = ev->value;
        return false;
    case ABS_MT_TOUCH_MAJOR:
        f->touch_major = ev->value;
        return false;
    case ABS_MT_TOUCH_MINOR:
        f->touch_minor = ev->value;
        return false;
    case ABS_MT_ORIENTATION:
        f->orientation = ev->value;
        return false;
    default:
        return false;
    }
}

static void run_ring(int64_t ms)
{
    if (!g.cfg.enabled)
        return;

    int slot;
    if (g.ring.engaged) {
        slot = g.ring.slot;
    } else if (g.active_count == 1) {
        slot = g.cur_slot;
    } else {
        return;
    }
    if (slot < 0 || slot >= MAX_SLOTS)
        return;
    struct finger *f = &g.fingers[slot];
    if (!f->active)
        return;

    bool was_engaged = g.ring.engaged;
    int notches = ring_feed(&g.ring, slot, f->tracking, f->x, f->y, ms, &g.cfg, &g.geom);
    if (g.ring.engaged && !was_engaged)
        LOGI("ring gesture started");
    if (notches)
        emit_wheel(notches);
}

/* ------------------------------------------------------------------ */
/* selftest                                                           */
/* ------------------------------------------------------------------ */

static int selftest(void)
{
    struct geom ge = {.cx = 512, .cy = 512, .hx = 512, .hy = 512, .res_x = 23.27, .res_y = 23.27};
    struct config cfg;
    config_defaults(&cfg);

    int failures = 0;

    /* 1) a finger circling the ring must scroll */
    {
        struct ring r;
        ring_reset(&r);
        int notches = 0;
        int64_t t = 1000;
        for (int i = 0; i <= 180; i++) {
            double a = -M_PI / 2 + (double)i * (2.0 * M_PI / 72.0); /* 2.5 circles */
            int x = (int)lround(ge.cx + cos(a) * 0.78 * ge.hx);
            int y = (int)lround(ge.cy + sin(a) * 0.78 * ge.hy);
            t += 8;
            notches += ring_feed(&r, 0, 7, x, y, t, &cfg, &ge);
        }
        printf("selftest circle:       %3d notches (expect |n| > 20)\n", notches);
        if (abs(notches) < 20)
            failures++;
    }

    /* 2) a straight radial swipe must not scroll */
    {
        struct ring r;
        ring_reset(&r);
        int notches = 0;
        int64_t t = 1000;
        for (int i = 0; i <= 60; i++) {
            double rn = 0.57 + 0.40 * (double)i / 60.0;
            int x = (int)lround(ge.cx + rn * ge.hx);
            int y = (int)lround(ge.cy + rn * 0.02 * ge.hy);
            t += 8;
            notches += ring_feed(&r, 0, 7, x, y, t, &cfg, &ge);
        }
        printf("selftest radial swipe: %3d notches (expect 0)\n", abs(notches));
        if (notches != 0)
            failures++;
    }

    /* 3) movement in the middle must not scroll */
    {
        struct ring r;
        ring_reset(&r);
        int notches = 0;
        int64_t t = 1000;
        for (int i = 0; i <= 180; i++) {
            double a = (double)i * (2.0 * M_PI / 72.0);
            int x = (int)lround(ge.cx + cos(a) * 0.20 * ge.hx);
            int y = (int)lround(ge.cy + sin(a) * 0.20 * ge.hy);
            t += 8;
            notches += ring_feed(&r, 0, 7, x, y, t, &cfg, &ge);
        }
        printf("selftest centre circle: %2d notches (expect 0)\n", abs(notches));
        if (notches != 0)
            failures++;
    }

    /* 4) sensitivity: more sensitive must produce more notches */
    {
        int counts[2] = {0, 0};
        int sens[2] = {10, 90};
        for (int k = 0; k < 2; k++) {
            struct config c = cfg;
            c.sensitivity = sens[k];
            struct ring r;
            ring_reset(&r);
            int64_t t = 1000;
            for (int i = 0; i <= 72; i++) {
                double a = -M_PI / 2 + (double)i * (2.0 * M_PI / 72.0);
                int x = (int)lround(ge.cx + cos(a) * 0.78 * ge.hx);
                int y = (int)lround(ge.cy + sin(a) * 0.78 * ge.hy);
                t += 8;
                counts[k] += ring_feed(&r, 0, 7, x, y, t, &c, &ge);
            }
        }
        printf("selftest sensitivity:  low=%d high=%d\n", abs(counts[0]), abs(counts[1]));
        if (!(abs(counts[1]) > abs(counts[0])))
            failures++;
    }

    printf("selftest: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* event filter test (no hardware needed)                             */
/* ------------------------------------------------------------------ */

static int64_t t_us;

static void t_feed(uint16_t type, uint16_t code, int value)
{
    struct input_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = type;
    ev.code = code;
    ev.value = value;
    ev.time.tv_sec = 0;
    ev.time.tv_usec = (long)(t_us % 1000000);
    g.frame_ms = ev_ms(&ev);

    if (type == EV_SYN && code == SYN_REPORT) {
        run_ring(g.frame_ms);
        frame_flush();
        t_us += 8000;
        return;
    }
    if (!update_state(&ev))
        frame_add(&ev, g.cur_slot);
}

static void t_touch(int slot, int id, int x, int y)
{
    t_feed(EV_ABS, ABS_MT_SLOT, slot);
    t_feed(EV_ABS, ABS_MT_TRACKING_ID, id);
    t_feed(EV_ABS, ABS_MT_POSITION_X, x);
    t_feed(EV_ABS, ABS_MT_POSITION_Y, y);
    t_feed(EV_SYN, SYN_REPORT, 0);
}

static void t_move(int slot, int x, int y)
{
    t_feed(EV_ABS, ABS_MT_SLOT, slot);
    t_feed(EV_ABS, ABS_MT_POSITION_X, x);
    t_feed(EV_ABS, ABS_MT_POSITION_Y, y);
    t_feed(EV_SYN, SYN_REPORT, 0);
}

static void t_lift(int slot)
{
    t_feed(EV_ABS, ABS_MT_SLOT, slot);
    t_feed(EV_ABS, ABS_MT_TRACKING_ID, -1);
    t_feed(EV_SYN, SYN_REPORT, 0);
}

static int t_last_slot(int slot, int code, int *value)
{
    int cur = 0;
    int found = -1;
    for (int i = 0; i < g_evlog.len; i++) {
        struct input_event *ev = &g_evlog.ev[i];
        if (ev->type != EV_ABS)
            continue;
        if (ev->code == ABS_MT_SLOT) {
            cur = ev->value;
            continue;
        }
        if (cur != slot || ev->code != code)
            continue;
        found = ev->value;
        if (value)
            *value = ev->value;
    }
    return found;
}

static int t_count(int code)
{
    int n = 0;
    for (int i = 0; i < g_evlog.len; i++)
        if (g_evlog.ev[i].type == EV_ABS && g_evlog.ev[i].code == code)
            n++;
    return n;
}

static void t_dump(void)
{
    for (int i = 0; i < g_evlog.len; i++) {
        struct input_event *ev = &g_evlog.ev[i];
        printf("    %-4s %-16s %d\n", ev_type_name(ev->type), ev_code_name(ev->type, ev->code),
               ev->value);
    }
}

static void t_reset(void)
{
    memset(&g.fingers, 0, sizeof(g.fingers));
    ring_reset(&g.ring);
    g.cur_slot = 0;
    g.active_count = 0;
    g.frame_len = 0;
    g_evlog.len = 0;
}

static int test_filter(void)
{
    memset(&g.caps, 0, sizeof(g.caps));
    for (int code = 0; code < ABS_CNT; code++) {
        g.caps.axes[code].used = true;
        g.caps.axes[code].info.minimum = 0;
        g.caps.axes[code].info.maximum = 4095;
        g.caps.axes[code].info.resolution = 40;
    }
    g.cfg.enabled = false; /* test the event filter only */
    g.cfg.two_finger_scroll = false;
    g.dry_run = true;

    int failures = 0;

    /* 1) two fingers down and moving: libinput must not see any movement,
     *    but must see both touches so a two finger tap still works */
    t_reset();
    t_touch(0, 100, 1000, 1000);
    t_touch(1, 101, 1400, 1000);
    for (int i = 1; i <= 20; i++) {
        t_move(0, 1000 + i * 20, 1000 + i * 5);
        t_move(1, 1400 + i * 20, 1000 + i * 5);
    }
    int tracking = t_count(ABS_MT_TRACKING_ID);
    int moved = t_count(ABS_MT_POSITION_X);
    printf("filter two fingers: %d tracking ids, %d position events (expect 2 and 2)\n", tracking,
           moved);
    if (tracking != 2 || moved != 2)
        failures++;

    /* 2) lifting one finger must not make the pointer jump */
    int before = 0;
    t_last_slot(0, ABS_MT_POSITION_X, &before);
    t_lift(1);
    t_move(0, 1400, 1100);
    int after = 0;
    t_last_slot(0, ABS_MT_POSITION_X, &after);
    printf("filter resume: last=%d after-lift=%d (expect equal)\n", before, after);
    if (before != after)
        failures++;

    /* 3) and afterwards motion is forwarded one to one */
    t_move(0, 1450, 1100);
    int later = 0;
    t_last_slot(0, ABS_MT_POSITION_X, &later);
    printf("filter resume delta: %d (expect 50)\n", later - after);
    if (later - after != 50)
        failures++;

    /* 4) three fingers are forwarded normally */
    t_reset();
    t_touch(0, 200, 1000, 1000);
    t_touch(1, 201, 1400, 1000);
    t_touch(2, 202, 1800, 1000);
    for (int i = 1; i <= 10; i++)
        t_move(2, 1800 + i * 10, 1000);
    printf("filter three fingers: %d position events (expect 13)\n", t_count(ABS_MT_POSITION_X));
    if (t_count(ABS_MT_POSITION_X) != 13)
        failures++;

    /* 5) with two finger scrolling enabled everything is forwarded */
    g.cfg.two_finger_scroll = true;
    t_reset();
    t_touch(0, 300, 1000, 1000);
    t_touch(1, 301, 1400, 1000);
    for (int i = 1; i <= 10; i++)
        t_move(0, 1000 + i * 20, 1000);
    printf("filter two fingers enabled: %d position events (expect > 10)\n",
           t_count(ABS_MT_POSITION_X));
    if (t_count(ABS_MT_POSITION_X) <= 10)
        failures++;
    g.cfg.two_finger_scroll = false;

    /* 6) a ring gesture keeps the pointer still, and a lift resyncs it */
    g.cfg.enabled = true;
    g.cfg.sensitivity = 55;
    g.cfg.ring_inner = 55;
    g.geom = (struct geom){.cx = 2048, .cy = 2048, .hx = 2048, .hy = 2048,
                           .res_x = 40, .res_y = 40};
    t_reset();
    t_touch(0, 400, 2048, 2048 - 1600);
    int spin = 0;
    for (int i = 1; i <= 120; i++) {
        double a = -M_PI / 2 + (double)i * (2.0 * M_PI / 72.0);
        t_move(0, (int)lround(2048 + cos(a) * 1600), (int)lround(2048 + sin(a) * 1600));
        spin = g.ring.engaged;
    }
    int positions = t_count(ABS_MT_POSITION_X);
    printf("filter ring: engaged=%d, %d position events (expect engaged, < 30)\n", spin, positions);
    if (!spin || positions >= 30)
        failures++;

    /* 7) ordinary pointer movement in the outer region must NOT engage the
     *    ring, otherwise the cursor freezes during normal use */
    g.cfg.enabled = true;
    t_reset();
    t_touch(0, 500, 2048 + (int)lround(0.9 * 2048), 2048);
    for (int i = 1; i <= 5; i++) {
        double a = (double)i * (4.0 * M_PI / 180.0);
        t_move(0, (int)lround(2048 + cos(a) * 0.9 * 2048),
               (int)lround(2048 + sin(a) * 0.9 * 2048));
    }
    printf("filter normal move: engaged=%d, %d position events (expect 0 and >= 6)\n",
           g.ring.engaged, t_count(ABS_MT_POSITION_X));
    if (g.ring.engaged || t_count(ABS_MT_POSITION_X) < 6)
        failures++;

    printf("filter test: %s\n", failures ? "FAILED" : "ok");
    if (failures) {
        printf("forwarded events:\n");
        t_dump();
    }
    return failures ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* config watch test (no hardware, no root)                            */
/* ------------------------------------------------------------------ */

static int write_text_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "we");
    if (!f)
        return -1;
    fputs(text, f);
    return fclose(f);
}

static bool watch_reload_pending(void)
{
    config_watch_drain();
    bool pending = g.reload_requested;
    g.reload_requested = false;
    return pending;
}

static int test_config_watch(void)
{
    char dir[] = "/tmp/sv1-watch-XXXXXX";
    if (!mkdtemp(dir)) {
        perror("mkdtemp");
        return 1;
    }
    snprintf(g.config_path, sizeof(g.config_path), "%s/sv1touchpadrc", dir);

    int failures = 0;
    if (config_watch_init() < 0) {
        rmdir(dir);
        return 1;
    }

    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/unrelated", dir);
    write_text_file(path, "x");
    if (watch_reload_pending()) {
        printf("config watch: unrelated file triggered a reload\n");
        failures++;
    }

    /* direct write (editors, echo >) */
    write_text_file(g.config_path, "[General]\nSensitivity=60\n");
    if (!watch_reload_pending()) {
        printf("config watch: direct write missed\n");
        failures++;
    }

    /* atomic replace (KConfig and the GTK page write temp + rename) */
    snprintf(path, sizeof(path), "%s/sv1touchpadrc.tmp", dir);
    write_text_file(path, "[General]\nSensitivity=70\n");
    rename(path, g.config_path);
    if (!watch_reload_pending()) {
        printf("config watch: atomic rename missed\n");
        failures++;
    }

    /* the daemon side: an event must reach the applied config, not just
     * the reload flag */
    config_defaults(&g.cfg);
    write_text_file(g.config_path, "[General]\nEnabled=false\nSensitivity=11\nRingInner=80\n");
    maybe_reload_config();
    if (g.cfg.enabled || g.cfg.sensitivity != 11 || g.cfg.ring_inner != 80) {
        printf("config watch: direct write not applied (enabled=%d sensitivity=%d ring=%d)\n",
               g.cfg.enabled, g.cfg.sensitivity, g.cfg.ring_inner);
        failures++;
    }

    snprintf(path, sizeof(path), "%s/sv1touchpadrc.tmp", dir);
    write_text_file(path, "[General]\nSensitivity=91\n");
    rename(path, g.config_path);
    maybe_reload_config();
    if (g.cfg.sensitivity != 91) {
        printf("config watch: atomic rename not applied (sensitivity=%d)\n",
               g.cfg.sensitivity);
        failures++;
    }

    close(g.config_ifd);
    g.config_ifd = -1;
    unlink(g.config_path);
    snprintf(path, sizeof(path), "%s/unrelated", dir);
    unlink(path);
    rmdir(dir);

    printf("config watch: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* main                                                               */
/* ------------------------------------------------------------------ */

static const char *usage =
    "usage: sv1-touchpad [options]\n"
    "\n"
    "  --config PATH     configuration file (default: ~/.config/sv1touchpadrc)\n"
    "  --device NAME     touchpad name substring (default: Synaptics TM3562-003)\n"
    "  --debug           verbose logging\n"
    "  --list-devices    list /dev/input devices and exit\n"
    "  --probe [PATH]    dump capabilities of a device and exit\n"
    "  --selftest        run the ring detection tests and exit\n"
    "  --test-filter     run the event filter tests and exit\n"
    "  --test-config-watch run the inotify config reload tests and exit\n"
    "  --dump-config     print the effective configuration and exit\n"
    "  --help            show this help\n";

int main(int argc, char **argv)
{
    config_path_init();
    config_defaults(&g.cfg);

    const char *config_override = NULL;
    const char *device_override = NULL;
    bool force_debug = false;
    bool dump_config = false;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            fputs(usage, stdout);
            return 0;
        } else if (!strcmp(argv[i], "--list-devices")) {
            list_devices();
            return 0;
        } else if (!strcmp(argv[i], "--selftest")) {
            return selftest();
        } else if (!strcmp(argv[i], "--test-filter")) {
            return test_filter();
        } else if (!strcmp(argv[i], "--test-config-watch")) {
            return test_config_watch();
        } else if (!strcmp(argv[i], "--dump-config")) {
            dump_config = true;
        } else if (!strcmp(argv[i], "--probe")) {
            const char *path = (i + 1 < argc && argv[i + 1][0] != '-') ? argv[++i]
                                                                     : "/dev/input/event0";
            probe(path);
            return 0;
        } else if (!strcmp(argv[i], "--config") && i + 1 < argc) {
            config_override = argv[++i];
        } else if (!strcmp(argv[i], "--device") && i + 1 < argc) {
            device_override = argv[++i];
        } else if (!strcmp(argv[i], "--debug")) {
            force_debug = true;
        } else {
            LOGE("unknown option %s", argv[i]);
            fputs(usage, stderr);
            return 2;
        }
    }

    if (config_override)
        snprintf(g.config_path, sizeof(g.config_path), "%s", config_override);
    config_load(&g.cfg, g.config_path);
    if (device_override)
        snprintf(g.cfg.device, sizeof(g.cfg.device), "%s", device_override);
    if (force_debug)
        g.cfg.debug = true;

    if (dump_config) {
        printf("config=%s\nenabled=%d\nsensitivity=%d\nring_inner=%d\ninvert=%d\n"
               "two_finger_scroll=%d\ndevice=%s\ndebug=%d\n",
               g.config_path, g.cfg.enabled, g.cfg.sensitivity, g.cfg.ring_inner,
               g.cfg.invert, g.cfg.two_finger_scroll, g.cfg.device, g.cfg.debug);
        return 0;
    }

    config_watch_init();

    char devpath[PATH_MAX];
    int rc = find_device(g.cfg.device, devpath, sizeof(devpath));
    if (rc < 0) {
        LOGE("cannot scan /sys/class/input: %s", strerror(errno));
        return 1;
    }
    if (rc == 0) {
        LOGE("no input device matching \"%s\" found", g.cfg.device);
        write_status("error: no device matching \"%s\"", g.cfg.device);
        return 1;
    }

    snprintf(g.dev_path, sizeof(g.dev_path), "%s", devpath);

    for (;;) {
        g.dev_fd = open(devpath, O_RDONLY | O_CLOEXEC);
        if (g.dev_fd >= 0)
            break;
        if (errno != EACCES && errno != EPERM) {
            LOGE("cannot open %s: %s", devpath, strerror(errno));
            write_status("error: cannot open %s: %s", devpath, strerror(errno));
            return 1;
        }
        LOGI("waiting for access to %s (session not active yet)", devpath);
        write_status("waiting: no access to %s", devpath);
        struct timespec delay = {.tv_sec = 0, .tv_nsec = 300000000};
        nanosleep(&delay, NULL);
    }

    if (read_caps(g.dev_fd, &g.caps) < 0) {
        LOGE("cannot read capabilities of %s: %s", devpath, strerror(errno));
        close(g.dev_fd);
        return 1;
    }
    if (!g.caps.axes[ABS_MT_POSITION_X].used || !g.caps.axes[ABS_MT_POSITION_Y].used ||
        !g.caps.axes[ABS_MT_SLOT].used) {
        LOGE("%s (%s) is not a multi-touch touchpad", devpath, g.caps.name);
        close(g.dev_fd);
        write_status("error: %s is not a multitouch touchpad", g.caps.name);
        return 1;
    }

    const struct input_absinfo *ax = &g.caps.axes[ABS_MT_POSITION_X].info;
    const struct input_absinfo *ay = &g.caps.axes[ABS_MT_POSITION_Y].info;
    g.geom.cx = ((double)ax->minimum + ax->maximum) / 2.0;
    g.geom.cy = ((double)ay->minimum + ay->maximum) / 2.0;
    g.geom.hx = ((double)ax->maximum - ax->minimum) / 2.0;
    g.geom.hy = ((double)ay->maximum - ay->minimum) / 2.0;
    g.geom.res_x = ax->resolution;
    g.geom.res_y = ay->resolution;
    if (g.geom.hx <= 0 || g.geom.hy <= 0) {
        LOGE("invalid touchpad geometry");
        close(g.dev_fd);
        return 1;
    }

    LOGI("device %s: %s (%dx%d units, res %g/%g)", devpath, g.caps.name,
         (int)(2 * g.geom.hx), (int)(2 * g.geom.hy), g.geom.res_x, g.geom.res_y);

    g.ui_tp_fd = create_touchpad_uinput(&g.caps);
    if (g.ui_tp_fd < 0) {
        LOGE("cannot create the virtual touchpad");
        write_status("error: cannot create the virtual touchpad");
        close(g.dev_fd);
        return 1;
    }
    g.ui_scroll_fd = create_scroll_uinput();
    if (g.ui_scroll_fd < 0)
        LOGW("cannot create the virtual scroll device, ring scrolling will not work");

    if (ioctl(g.dev_fd, EVIOCGRAB, 1) < 0) {
        destroy_uinput(g.ui_tp_fd);
        destroy_uinput(g.ui_scroll_fd);
        close(g.dev_fd);
        write_status("error: cannot grab %s: %s", devpath, strerror(errno));
        return 1;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);

    ring_reset(&g.ring);
    g.cur_slot = 0;
    write_status("running: %s", g.caps.name);
    LOGI("running, ring scrolling %s (%.1f deg per notch, ring inner %d%%), two finger scrolling %s",
         g.cfg.enabled ? "enabled" : "disabled",
         sv1_touchpad_degrees_per_notch(g.cfg.sensitivity), g.cfg.ring_inner,
         g.cfg.two_finger_scroll ? "enabled" : "disabled");

    static unsigned char rdbuf[sizeof(struct input_event) * 64];
    size_t rdlen = 0;

    while (!g_quit) {
        if (g.reload_requested)
            maybe_reload_config();

        struct pollfd pfd[2] = {
            {.fd = g.dev_fd, .events = POLLIN},
            {.fd = g.config_ifd, .events = POLLIN},
        };
        nfds_t nfds = g.config_ifd >= 0 ? 2 : 1;
        int pr = poll(pfd, nfds, 1000);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            LOGE("poll failed: %s", strerror(errno));
            break;
        }
        if (pr == 0) {
            check_access();
            continue;
        }
        if (nfds > 1 && (pfd[1].revents & POLLIN))
            maybe_reload_config();
        if (pfd[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            LOGW("device disappeared");
            break;
        }
        if (!(pfd[0].revents & POLLIN))
            continue;

        ssize_t n = read(g.dev_fd, rdbuf + rdlen, sizeof(rdbuf) - rdlen);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            LOGW("read failed: %s", strerror(errno));
            break;
        }
        if (n == 0)
            break;
        rdlen += (size_t)n;

        if (g.paused) {
            /* another user's session owns the touchpad right now */
            rdlen = 0;
            continue;
        }

        size_t off = 0;
        while (rdlen - off >= sizeof(struct input_event)) {
            struct input_event ev;
            memcpy(&ev, rdbuf + off, sizeof(ev));
            off += sizeof(ev);
            g.frame_ms = ev_ms(&ev);

            if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
                run_ring(g.frame_ms);
                frame_flush();
                continue;
            }
            if (ev.type == EV_SYN && ev.code == SYN_DROPPED) {
                ring_reset(&g.ring);
                memset(g.fingers, 0, sizeof(g.fingers));
                g.active_count = 0;
                continue;
            }
            bool drop_event = update_state(&ev);
            if (drop_event)
                continue;
            frame_add(&ev, g.cur_slot);
        }
        if (off > 0) {
            memmove(rdbuf, rdbuf + off, rdlen - off);
            rdlen -= off;
        }
    }

    LOGI("shutting down");
    frame_flush();
    ioctl(g.dev_fd, EVIOCGRAB, 0);
    destroy_uinput(g.ui_tp_fd);
    destroy_uinput(g.ui_scroll_fd);
    close(g.dev_fd);
    remove_status();
    return 0;
}
