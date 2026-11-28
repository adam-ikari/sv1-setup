// SPDX-License-Identifier: MIT
//
// Internal-keyboard-only evdev remapper: JIS 106 keycaps -> US XKB symbols.
// KWin cannot set a per-device layout, so we grab the internal AT keyboard and
// mirror it to a virtual keyboard, translating each key according to what is
// printed on the keycap. External keyboards are never touched.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define NAME "JP106 Keyboard Map"
#define MAX_EVENTS 128
#define BITS_PER_LONG (8 * sizeof(unsigned long))
#define NBITS(x) ((((x) - 1) / BITS_PER_LONG) + 1)

static int ui_fd = -1;
static int dev_fd = -1;
static volatile sig_atomic_t quit;

static void on_signal(int s) { (void)s; quit = 1; }

static bool read_file(const char *path, char *buf, size_t len)
{
    FILE *f = fopen(path, "re");
    if (!f) return false;
    size_t n = fread(buf, 1, len - 1, f);
    fclose(f);
    buf[n] = 0;
    return true;
}

static bool find_internal(char *out, size_t len)
{
    DIR *d = opendir("/sys/class/input");
    if (!d) return false;
    struct dirent *de;
    bool found = false;
    while ((de = readdir(d))) {
        if (strncmp(de->d_name, "event", 5)) continue;
        char path[PATH_MAX], name[256], resolved[PATH_MAX];
        snprintf(path, sizeof(path), "/sys/class/input/%s/device/name", de->d_name);
        if (!read_file(path, name, sizeof(name))) continue;
        char *nl = strchr(name, '\n');
        if (nl) *nl = 0;
        if (strcmp(name, "AT Translated Set 2 keyboard")) continue;
        snprintf(path, sizeof(path), "/sys/class/input/%s/device", de->d_name);
        if (realpath(path, resolved) && strstr(resolved, "/devices/virtual/")) continue;
        snprintf(out, len, "/dev/input/%s", de->d_name);
        found = true;
        break;
    }
    closedir(d);
    return found;
}

static int read_caps(int fd, unsigned long *ev, unsigned long *key, unsigned long *abs,
                     struct input_absinfo *ai)
{
    memset(ev, 0, NBITS(EV_MAX) * sizeof(long));
    memset(key, 0, NBITS(KEY_MAX) * sizeof(long));
    memset(abs, 0, NBITS(ABS_MAX) * sizeof(long));
    memset(ai, 0, ABS_CNT * sizeof(*ai));
    if (ioctl(fd, EVIOCGBIT(0, NBITS(EV_MAX) * sizeof(long)), ev) < 0) return -1;
    ioctl(fd, EVIOCGBIT(EV_KEY, NBITS(KEY_MAX) * sizeof(long)), key);
    ioctl(fd, EVIOCGBIT(EV_ABS, NBITS(ABS_MAX) * sizeof(long)), abs);
    for (int c = 0; c < ABS_CNT; c++) {
        if (!(abs[c / BITS_PER_LONG] & (1UL << (c % BITS_PER_LONG)))) continue;
        struct input_absinfo a;
        if (ioctl(fd, EVIOCGABS(c), &a) < 0 || a.maximum <= a.minimum) continue;
        ai[c] = a;
    }
    return 0;
}

static int create_uinput(const unsigned long *ev, const unsigned long *key,
                         const unsigned long *abs, const struct input_absinfo *ai)
{
    int fd = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
    if (fd < 0) { perror("uinput"); return -1; }
    for (int t = 1; t < EV_MAX; t++)
        if (ev[t / BITS_PER_LONG] & (1UL << (t % BITS_PER_LONG))) ioctl(fd, UI_SET_EVBIT, t);
    for (int c = 0; c < KEY_CNT; c++)
        if (key[c / BITS_PER_LONG] & (1UL << (c % BITS_PER_LONG))) ioctl(fd, UI_SET_KEYBIT, c);
    ioctl(fd, UI_SET_KEYBIT, KEY_VOICECOMMAND); /* not advertised by the real JIS keyboard */
    for (int c = 0; c < ABS_CNT; c++) {
        if (!(abs[c / BITS_PER_LONG] & (1UL << (c % BITS_PER_LONG)))) continue;
        struct uinput_abs_setup s = {0};
        s.code = c;
        s.absinfo = ai[c];
        if (ioctl(fd, UI_ABS_SETUP, &s) == 0) ioctl(fd, UI_SET_ABSBIT, c);
    }
    struct uinput_setup su = {0};
    su.id.bustype = BUS_I8042;
    su.id.vendor = 0x0001;
    su.id.product = 0x0001;
    snprintf(su.name, sizeof(su.name), "%s", NAME);
    if (ioctl(fd, UI_DEV_SETUP, &su) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
        perror("uinput create");
        close(fd);
        return -1;
    }
    return fd;
}

/* keycap -> US symbol / action. Extra modifiers are injected when needed. */
static bool remap(int code, bool shift, int *out, bool *need_shift, bool *need_ctrl,
                  bool *suppress_shift)
{
    *need_shift = false;
    *need_ctrl = false;
    *suppress_shift = false;
    switch (code) {
    /* Physical Zenkaku/Hankaku key reports KEY_GRAVE on this machine;
       Zenkaku/Hankaku (85) is not in its key bitmap. Toggle the input method. */
    case KEY_GRAVE:
    case KEY_ZENKAKUHANKAKU: *out = KEY_SPACE; *need_ctrl = true; return true;
    case KEY_2: if (shift) { *out = KEY_APOSTROPHE; *need_shift = true; } else *out = KEY_2; return true;
    case KEY_6: if (shift) { *out = KEY_7; *need_shift = true; } else *out = KEY_6; return true;
    case KEY_7: if (shift) { *out = KEY_APOSTROPHE; *suppress_shift = true; }  /* ' */
                else *out = KEY_7;
                return true;
    case KEY_8: if (shift) { *out = KEY_9; *need_shift = true; } else *out = KEY_8; return true;
    case KEY_9: if (shift) { *out = KEY_0; *need_shift = true; } else *out = KEY_9; return true;
    case KEY_0: *out = KEY_0;                       /* no shifted symbol on the keycap */
                if (shift) *suppress_shift = true;
                return true;
    case KEY_MINUS: if (shift) { *out = KEY_EQUAL; *suppress_shift = true; } /* = */
                    else *out = KEY_MINUS;
                    return true;                                            /* - */
    case KEY_EQUAL: if (shift) { *out = KEY_GRAVE; *need_shift = true; }
                    else { *out = KEY_6; *need_shift = true; } return true;
    case KEY_YEN: *out = KEY_4; *need_shift = true; return true;            /* $ */
    case KEY_MUHENKAN: *out = KEY_PAGEUP; return true;                     /* 無変換 */
    case KEY_HENKAN: *out = KEY_PAGEDOWN; return true;                     /* 変換 */
    case KEY_KATAKANAHIRAGANA: *out = KEY_VOICECOMMAND; return true;       /* かな -> voice input */
    case KEY_RO: if (shift) { *out = KEY_MINUS; *need_shift = true; }      /* _ */
                 else *out = KEY_BACKSLASH;                               /* \ */
                 return true;
    case KEY_LEFTBRACE: if (shift) { *out = KEY_GRAVE; *suppress_shift = true; }
                        else { *out = KEY_2; *need_shift = true; } return true; // @ `
    case KEY_RIGHTBRACE: *out = KEY_LEFTBRACE; return true;                // [ {
    case KEY_SEMICOLON: if (shift) { *out = KEY_EQUAL; *need_shift = true; }  /* + */
                        else *out = KEY_SEMICOLON;                             /* ; */
                        return true;
    case KEY_APOSTROPHE: if (shift) { *out = KEY_8; *need_shift = true; }
                         else { *out = KEY_SEMICOLON; *need_shift = true; } return true; // : *
    case KEY_BACKSLASH: *out = KEY_RIGHTBRACE; return true;                // ] }
    default: return false;
    }
}

/* Batch output: uinput accepts many events in one write, so emit the whole
   pending frame (plus its SYN) with a single syscall. Flush rather than drop
   events when the buffer fills. */
static void flush_events(struct input_event *evs, int *n)
{
    if (*n <= 0) return;
    struct input_event syn = {0};
    syn.type = EV_SYN;
    syn.code = SYN_REPORT;
    evs[(*n)++] = syn;
    if (write(ui_fd, evs, (size_t)*n * sizeof(*evs)) < 0) { /* device gone */ }
    *n = 0;
}

static void push_event(struct input_event *evs, int *n, const struct input_event *e)
{
    if (*n >= MAX_EVENTS - 8) flush_events(evs, n);
    evs[(*n)++] = *e;
}

int main(void)
{
    char path[PATH_MAX];
    if (!find_internal(path, sizeof(path))) {
        fprintf(stderr, "jp106-remap: internal keyboard not found\n");
        return 1;
    }
    dev_fd = open(path, O_RDONLY | O_CLOEXEC);
    if (dev_fd < 0) { perror(path); return 1; }

    unsigned long evb[NBITS(EV_MAX)], keyb[NBITS(KEY_MAX)], absb[NBITS(ABS_MAX)];
    struct input_absinfo ai[ABS_CNT];
    if (read_caps(dev_fd, evb, keyb, absb, ai) < 0) return 1;
    ui_fd = create_uinput(evb, keyb, absb, ai);
    if (ui_fd < 0) return 1;
    if (ioctl(dev_fd, EVIOCGRAB, 1) < 0) { perror("grab"); return 1; }

    struct sigaction sa = {0};
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    bool shift = false, ctrl = false, injected = false, inj_shift = false, inj_ctrl = false;
    bool shift_left = false, shift_right = false, suppressed_left = false, suppressed_right = false;
    int injected_code = -1;
    struct input_event evs[MAX_EVENTS];
    int n = 0;

    struct input_event buf[32];
    while (!quit) {
        /* evdev always returns whole events; read a batch per syscall. */
        ssize_t r = read(dev_fd, buf, sizeof(buf));
        if (r <= 0) {
            if (r < 0 && errno == EINTR) continue;
            break;
        }
        int count = (int)(r / sizeof(buf[0]));
        for (int j = 0; j < count; j++) {
        struct input_event e = buf[j];
        if (e.type == EV_SYN && e.code == SYN_REPORT) {
            flush_events(evs, &n);
            continue;
        }
        if (e.type == EV_KEY && e.code == KEY_LEFTSHIFT) shift_left = e.value > 0;
        if (e.type == EV_KEY && e.code == KEY_RIGHTSHIFT) shift_right = e.value > 0;
        shift = shift_left || shift_right;
        if (e.type == EV_KEY && (e.code == KEY_LEFTCTRL || e.code == KEY_RIGHTCTRL))
            ctrl = e.value > 0;

        int out;
        bool need_shift, need_ctrl, suppress_shift;
        if (e.type == EV_KEY && remap(e.code, shift, &out, &need_shift, &need_ctrl, &suppress_shift)) {
            {
                if (e.value > 0) {
                    if (need_shift && !shift) {
                        struct input_event k = {0};
                        k.type = EV_KEY; k.code = KEY_LEFTSHIFT; k.value = 1;
                        push_event(evs, &n, &k);
                        injected = true; inj_shift = true;
                    }
                    if (need_ctrl && !ctrl) {
                        struct input_event k = {0};
                        k.type = EV_KEY; k.code = KEY_LEFTCTRL; k.value = 1;
                        push_event(evs, &n, &k);
                        injected = true; inj_ctrl = true;
                    }
                    if (suppress_shift) {
                        if (shift_left) {
                            struct input_event k = {0};
                            k.type = EV_KEY; k.code = KEY_LEFTSHIFT; k.value = 0;
                            push_event(evs, &n, &k);
                            suppressed_left = true;
                        }
                        if (shift_right) {
                            struct input_event k = {0};
                            k.type = EV_KEY; k.code = KEY_RIGHTSHIFT; k.value = 0;
                            push_event(evs, &n, &k);
                            suppressed_right = true;
                        }
                    }
                    injected_code = out;
                }
                struct input_event k = e;
                k.code = out;
                push_event(evs, &n, &k);
                if (e.value == 0 && injected && injected_code == out) {
                    if (inj_shift) {
                        struct input_event s = {0};
                        s.type = EV_KEY; s.code = KEY_LEFTSHIFT; s.value = 0;
                        push_event(evs, &n, &s);
                    }
                    if (inj_ctrl) {
                        struct input_event s = {0};
                        s.type = EV_KEY; s.code = KEY_LEFTCTRL; s.value = 0;
                        push_event(evs, &n, &s);
                    }
                    /* Restore Shift only if it is still physically held;
                       otherwise a Shift released before this key would get
                       stuck down on the virtual keyboard. */
                    if (suppressed_left && shift_left) {
                        struct input_event s = {0};
                        s.type = EV_KEY; s.code = KEY_LEFTSHIFT; s.value = 1;
                        push_event(evs, &n, &s);
                    }
                    suppressed_left = false;
                    if (suppressed_right && shift_right) {
                        struct input_event s = {0};
                        s.type = EV_KEY; s.code = KEY_RIGHTSHIFT; s.value = 1;
                        push_event(evs, &n, &s);
                    }
                    suppressed_right = false;
                    injected = false; inj_shift = false; inj_ctrl = false;
                    injected_code = -1;
                }
            }
        } else {
            push_event(evs, &n, &e);
        }
        }
        flush_events(evs, &n);
    }

    ioctl(dev_fd, EVIOCGRAB, 0);
    ioctl(ui_fd, UI_DEV_DESTROY);
    close(ui_fd);
    close(dev_fd);
    return 0;
}
