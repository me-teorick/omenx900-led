/*
 * turbine-led - Rotating comet sweep animation for the HP OMEN X 900
 * front chassis lighting (Nuvoton USB HID 0416:e00c, 9 zones).
 *
 * Self-contained companion to omenx900-led: same 64-byte report protocol
 * and the same device auto-detection, but drives the controller in a loop
 * so a bright comet sweeps around the 8 edge zones, leaving a dimming
 * tail, while the center logo breathes (sine-wave color cycle) -- the
 * visual effect of an airplane turbine running.
 *
 * Protocol (identical to omenx900-led):
 *   64-byte write to /dev/hidrawN:
 *     [0] = 0x01                      report ID
 *     [1] = 0x00
 *     [2] = 0x12                      command (set)
 *     [3] = mode  0x01 static, ... 0x05 off
 *     [4] = 0x01
 *     [5] = 0x01
 *     [6..7] = 0x00
 *     [8..34] = 9 x RGB (zone 0..8)   R,G,B per zone
 *     [35..47] = 0x00
 *     [48] = brightness 0..100
 *     [49] = type  0x0a static, ... 0x00 off
 *     [50..63] = 0x00
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <stdint.h>
#include <signal.h>
#include <time.h>
#include <math.h>

#define VENDOR_ID  0x0416
#define PRODUCT_ID 0xe00c

#define REPORT_SIZE 64
#define N_ZONES     9

/* ring order around the center, clockwise, alternating outer/inner edges */
static const int ring[8] = { 0, 5, 1, 6, 2, 7, 3, 4 };

/* tail intensities by distance (index 0 unused): out = (c * pct) / 100 */
static const int tail_pct[4] = { 0, 40, 15, 8 };

static volatile sig_atomic_t stop_requested = 0;

static void on_signal(int sig)
{
    (void)sig;
    stop_requested = 1;
}

/* sleep for ms milliseconds (nanosleep is not restarted by SA_RESTART, so
 * a stop signal interrupts it promptly) */
static void sleep_ms(int ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

/* build a full 64-byte report from 9 zone colors + brightness */
static void build_report(uint8_t *report, const uint8_t colors[N_ZONES][3],
                         uint8_t brightness)
{
    memset(report, 0, REPORT_SIZE);
    report[0] = 0x01;        /* report ID */
    report[2] = 0x12;        /* command: set */
    report[3] = 0x01;        /* mode: static */
    report[4] = 0x01;
    report[5] = 0x01;
    report[48] = brightness; /* brightness 0..100 */
    report[49] = 0x0a;       /* type: static */
    for (int z = 0; z < N_ZONES; z++) {
        report[8 + z * 3 + 0] = colors[z][0];
        report[8 + z * 3 + 1] = colors[z][1];
        report[8 + z * 3 + 2] = colors[z][2];
    }
}

/* build the "off" report (mode 0x05) */
static void build_off(uint8_t *report)
{
    memset(report, 0, REPORT_SIZE);
    report[0] = 0x01;
    report[2] = 0x12;
    report[3] = 0x05;        /* mode: off */
    report[4] = 0x01;
    report[5] = 0x01;
    report[48] = 0;          /* brightness 0 */
    /* type stays 0x00 (off) */
}

/* find the hidraw node for our VID/PID by scanning /sys/class/hidraw */
static int find_hidraw(char *out, size_t outsz)
{
    DIR *d = opendir("/sys/class/hidraw");
    struct dirent *e;
    if (!d)
        return -1;
    while ((e = readdir(d)) != NULL) {
        char path[512], buf[64];
        int vid = -1, pid = -1;
        if (e->d_name[0] == '.')
            continue;
        snprintf(path, sizeof(path),
                 "/sys/class/hidraw/%s/device/../../idVendor", e->d_name);
        FILE *f = fopen(path, "r");
        if (f) {
            if (fgets(buf, sizeof(buf), f))
                vid = (int)strtol(buf, NULL, 16);
            fclose(f);
        }
        snprintf(path, sizeof(path),
                 "/sys/class/hidraw/%s/device/../../idProduct", e->d_name);
        f = fopen(path, "r");
        if (f) {
            if (fgets(buf, sizeof(buf), f))
                pid = (int)strtol(buf, NULL, 16);
            fclose(f);
        }
        if (vid == VENDOR_ID && pid == PRODUCT_ID) {
            int len = snprintf(out, outsz, "/dev/%s", e->d_name);
            closedir(d);
            if (len < 0 || (size_t)len >= outsz)
                return -1;
            return 0;
        }
    }
    closedir(d);
    return -1;
}

/* verify that a given hidraw device path belongs to our VID/PID */
static int verify_device(const char *devpath)
{
    const char *base = strrchr(devpath, '/');
    char path[512], buf[64];
    int vid = -1, pid = -1;
    FILE *f;
    if (!base)
        return -1;
    snprintf(path, sizeof(path),
             "/sys/class/hidraw/%s/device/../../idVendor", base + 1);
    f = fopen(path, "r");
    if (f) {
        if (fgets(buf, sizeof(buf), f))
            vid = (int)strtol(buf, NULL, 16);
        fclose(f);
    }
    snprintf(path, sizeof(path),
             "/sys/class/hidraw/%s/device/../../idProduct", base + 1);
    f = fopen(path, "r");
    if (f) {
        if (fgets(buf, sizeof(buf), f))
            pid = (int)strtol(buf, NULL, 16);
        fclose(f);
    }
    if (vid == VENDOR_ID && pid == PRODUCT_ID)
        return 0;
    return -1;
}

/* strict RRGGBB parser: exactly 6 hex digits */
static int parse_hex_color(const char *s, uint8_t *r, uint8_t *g, uint8_t *b)
{
    unsigned long v;
    int i;
    if (!s || strlen(s) != 6)
        return -1;
    for (i = 0; i < 6; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
              (c >= 'A' && c <= 'F')))
            return -1;
    }
    v = strtoul(s, NULL, 16);
    *r = (v >> 16) & 0xff;
    *g = (v >> 8) & 0xff;
    *b = v & 0xff;
    return 0;
}

/* strict brightness parser: full string consumed, 0..100 */
static int parse_brightness(const char *s, int *out)
{
    char *end;
    long n;
    if (!s || !*s)
        return -1;
    n = strtol(s, &end, 10);
    if (*end != '\0' || n < 0 || n > 100)
        return -1;
    *out = (int)n;
    return 0;
}

/* scale a color channel-wise by pct (0..100), truncating: out = (c*pct)/100 */
static void scale_color(const uint8_t in[3], uint8_t out[3], int pct)
{
    out[0] = (uint8_t)((in[0] * pct) / 100);
    out[1] = (uint8_t)((in[1] * pct) / 100);
    out[2] = (uint8_t)((in[2] * pct) / 100);
}

/* sine-wave color for the breathing logo at a given frame:
 * t = (1 - cos(2*pi*phase/period)) / 2, then out = lerp(from, to, t).
 * The midpoint is snapped to exactly 0.5 so the breath is symmetric
 * (phase period/4 and 3*period/4 both land on the exact midpoint color;
 * without the snap, floating-point cos(pi/2) vs cos(3*pi/2) would differ
 * by one step). period must be even so both endpoints are reached. */
static void breathe_color(uint8_t out[3], long frame,
                          const uint8_t from[3], const uint8_t to[3],
                          int period)
{
    static const double tau = 2.0 * acos(-1.0); /* 2*pi, computed once */
    double phase = (double)(frame % period);
    double t = (1.0 - cos(tau * phase / period)) / 2.0;
    if (fabs(t - 0.5) < 1e-9)
        t = 0.5;
    for (int c = 0; c < 3; c++)
        out[c] = (uint8_t)lround(from[c] * (1.0 - t) + to[c] * t);
}

/* ring index for a frame number (handles negative frames for the tail) */
static int ring_pos(long frame, int reverse)
{
    int idx = (int)(frame % 8);
    if (idx < 0)
        idx += 8;
    if (reverse)
        idx = (8 - idx) % 8;
    return ring[idx];
}

/* build the 9 zone colors for one animation frame.
 * logo_mode: 0 = breathe, 1 = off, 2 = static */
static void build_frame(uint8_t colors[N_ZONES][3], long frame, int reverse,
                        const uint8_t color[3], int logo_mode,
                        const uint8_t static_logo[3],
                        const uint8_t breathe_from[3],
                        const uint8_t breathe_to[3],
                        int breathe_period, int tail)
{
    memset(colors, 0, N_ZONES * 3);
    memcpy(colors[ring_pos(frame, reverse)], color, 3); /* head */
    for (int d = 1; d <= tail; d++) {
        uint8_t scaled[3];
        scale_color(color, scaled, tail_pct[d]);
        memcpy(colors[ring_pos(frame - d, reverse)], scaled, 3);
    }
    if (logo_mode == 1)
        return; /* logo off */
    uint8_t hub[3];
    if (logo_mode == 2)
        memcpy(hub, static_logo, 3); /* static logo */
    else
        breathe_color(hub, frame, breathe_from, breathe_to, breathe_period);
    memcpy(colors[8], hub, 3); /* logo hub */
}

static void usage(const char *argv0)
{
    fprintf(stderr,
        "Usage: %s [options]\n"
        "\n"
        "Animates the HP OMEN X 900 front chassis lighting as a rotating\n"
        "comet sweep (airplane turbine effect). Runs until interrupted.\n"
        "\n"
        "Options:\n"
        "  -c, --color RRGGBB       comet color (default FF4500)\n"
        "  -l, --logo RRGGBB|off    static hub color, or off (default: breathe)\n"
        "  --breathe-from RRGGBB    breathe start color (default 00FF00 green)\n"
        "  --breathe-to RRGGBB      breathe end color (default 80FF00 lime)\n"
        "  --breathe-period N       breathe cycle in frames, even 2..1024\n"
        "                           (default 32 = 4x the 8-frame revolution)\n"
        "  -s, --speed MS           ms per frame (default 200)\n"
        "  -b, --brightness 0..100  overall brightness (default 100)\n"
        "  -t, --tail N             comet tail length 0..3 (default 2)\n"
        "  -d, --device PATH        hidraw device (default: auto-detect)\n"
        "  -r, --reverse            sweep counter-clockwise\n"
        "  -n, --dry-run            print frames without writing\n"
        "  -f, --frames N           run N frames then exit (0 = forever, default 0)\n"
        "  -w, --wait SEC           retry device detection up to SEC s (default 30)\n"
        "  -h, --help               show this help\n",
        argv0);
}

int main(int argc, char **argv)
{
    const char *devpath = NULL;
    uint8_t color[3] = { 0xff, 0x45, 0x00 }; /* default FF4500 */
    uint8_t logo[3] = { 0, 0, 0 };
    int logo_set = 0; /* 0 = breathe (default), 1 = off, 2 = static */
    uint8_t breathe_from[3] = { 0x00, 0xff, 0x00 }; /* bright green */
    uint8_t breathe_to[3] = { 0x80, 0xff, 0x00 };   /* lime */
    int breathe_period = 32; /* 4x the 8-frame revolution */
    int breathe_opts_set = 0; /* any --breathe-* given explicitly */
    int speed_ms = 200;
    int brightness = 100;
    int tail = 2;
    int reverse = 0;
    int dry_run = 0;
    long frames = 0;
    int wait_sec = 30;
    int i;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-c") || !strcmp(argv[i], "--color")) {
            if (i + 1 >= argc) { usage(argv[0]); return 2; }
            if (parse_hex_color(argv[++i], &color[0], &color[1], &color[2]) != 0) {
                fprintf(stderr, "error: invalid color: %s (expected RRGGBB)\n",
                        argv[i]);
                return 2;
            }
        } else if (!strcmp(argv[i], "-l") || !strcmp(argv[i], "--logo")) {
            if (i + 1 >= argc) { usage(argv[0]); return 2; }
            i++;
            if (!strcmp(argv[i], "off")) {
                logo_set = 1;
            } else if (parse_hex_color(argv[i], &logo[0], &logo[1], &logo[2]) != 0) {
                fprintf(stderr, "error: invalid logo color: %s "
                        "(expected RRGGBB or 'off')\n", argv[i]);
                return 2;
            } else {
                logo_set = 2;
            }
        } else if (!strcmp(argv[i], "--breathe-from")) {
            if (i + 1 >= argc) { usage(argv[0]); return 2; }
            breathe_opts_set = 1;
            if (parse_hex_color(argv[++i], &breathe_from[0], &breathe_from[1],
                                &breathe_from[2]) != 0) {
                fprintf(stderr, "error: invalid breathe-from color: %s "
                        "(expected RRGGBB)\n", argv[i]);
                return 2;
            }
        } else if (!strcmp(argv[i], "--breathe-to")) {
            if (i + 1 >= argc) { usage(argv[0]); return 2; }
            breathe_opts_set = 1;
            if (parse_hex_color(argv[++i], &breathe_to[0], &breathe_to[1],
                                &breathe_to[2]) != 0) {
                fprintf(stderr, "error: invalid breathe-to color: %s "
                        "(expected RRGGBB)\n", argv[i]);
                return 2;
            }
        } else if (!strcmp(argv[i], "--breathe-period")) {
            char *end;
            long v;
            if (i + 1 >= argc) { usage(argv[0]); return 2; }
            breathe_opts_set = 1;
            v = strtol(argv[++i], &end, 10);
            if (*end != '\0' || v < 2 || v > 1024 || (v % 2) != 0) {
                fprintf(stderr, "error: invalid breathe-period: %s "
                        "(expected even, 2..1024)\n", argv[i]);
                return 2;
            }
            breathe_period = (int)v;
        } else if (!strcmp(argv[i], "-s") || !strcmp(argv[i], "--speed")) {
            char *end;
            long v;
            if (i + 1 >= argc) { usage(argv[0]); return 2; }
            v = strtol(argv[++i], &end, 10);
            if (*end != '\0' || v < 1 || v > 60000) {
                fprintf(stderr, "error: invalid speed: %s (expected ms, 1..60000)\n",
                        argv[i]);
                return 2;
            }
            speed_ms = (int)v;
        } else if (!strcmp(argv[i], "-b") || !strcmp(argv[i], "--brightness")) {
            if (i + 1 >= argc) { usage(argv[0]); return 2; }
            if (parse_brightness(argv[++i], &brightness) != 0) {
                fprintf(stderr, "error: invalid brightness: %s (expected 0..100)\n",
                        argv[i]);
                return 2;
            }
        } else if (!strcmp(argv[i], "-t") || !strcmp(argv[i], "--tail")) {
            char *end;
            long v;
            if (i + 1 >= argc) { usage(argv[0]); return 2; }
            v = strtol(argv[++i], &end, 10);
            if (*end != '\0' || v < 0 || v > 3) {
                fprintf(stderr, "error: invalid tail: %s (expected 0..3)\n",
                        argv[i]);
                return 2;
            }
            tail = (int)v;
        } else if (!strcmp(argv[i], "-d") || !strcmp(argv[i], "--device")) {
            if (i + 1 >= argc) { usage(argv[0]); return 2; }
            devpath = argv[++i];
        } else if (!strcmp(argv[i], "-r") || !strcmp(argv[i], "--reverse")) {
            reverse = 1;
        } else if (!strcmp(argv[i], "-n") || !strcmp(argv[i], "--dry-run")) {
            dry_run = 1;
        } else if (!strcmp(argv[i], "-f") || !strcmp(argv[i], "--frames")) {
            char *end;
            long v;
            if (i + 1 >= argc) { usage(argv[0]); return 2; }
            v = strtol(argv[++i], &end, 10);
            if (*end != '\0' || v < 0) {
                fprintf(stderr, "error: invalid frames: %s (expected >= 0)\n",
                        argv[i]);
                return 2;
            }
            frames = v;
        } else if (!strcmp(argv[i], "-w") || !strcmp(argv[i], "--wait")) {
            char *end;
            long v;
            if (i + 1 >= argc) { usage(argv[0]); return 2; }
            v = strtol(argv[++i], &end, 10);
            if (*end != '\0' || v < 0 || v > 3600) {
                fprintf(stderr, "error: invalid wait: %s "
                        "(expected seconds, 0..3600)\n", argv[i]);
                return 2;
            }
            wait_sec = (int)v;
        } else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "error: unknown option: %s\n", argv[i]);
            usage(argv[0]);
            return 2;
        }
    }

    if (breathe_opts_set && logo_set != 0)
        fprintf(stderr, "warning: --breathe-* options are ignored when "
                        "--logo is set (logo is static or off)\n");

    int fd = -1;
    char auto_dev[128];

    if (!dry_run) {
        signal(SIGINT, on_signal);
        signal(SIGTERM, on_signal);
        signal(SIGHUP, on_signal);

        const char *dev = devpath;
        if (!dev) {
            int waited_ms = 0;
            for (;;) {
                if (stop_requested)
                    break;
                if (find_hidraw(auto_dev, sizeof(auto_dev)) == 0) {
                    dev = auto_dev;
                    break;
                }
                if (waited_ms >= wait_sec * 1000) {
                    fprintf(stderr, "error: could not find hidraw device for "
                            "%04x:%04x\n", VENDOR_ID, PRODUCT_ID);
                    return 1;
                }
                sleep_ms(500);
                waited_ms += 500;
            }
        } else if (verify_device(dev) != 0) {
            fprintf(stderr, "error: %s is not the %04x:%04x lighting controller\n",
                    dev, VENDOR_ID, PRODUCT_ID);
            return 1;
        }

        if (!dev) {
            /* stopped while waiting for the device */
            printf("turbine-led: stopped\n");
            return 0;
        }

        fd = open(dev, O_WRONLY);
        if (fd < 0) {
            fprintf(stderr, "error: cannot open %s: %s\n", dev, strerror(errno));
            return 1;
        }
        printf("turbine-led: device %s, color %02X%02X%02X, %d ms/frame, logo ",
               dev, color[0], color[1], color[2], speed_ms);
        if (logo_set == 1)
            printf("off\n");
        else if (logo_set == 2)
            printf("%02X%02X%02X\n", logo[0], logo[1], logo[2]);
        else
            printf("breathe %02X%02X%02X->%02X%02X%02X (%d frames)\n",
                   breathe_from[0], breathe_from[1], breathe_from[2],
                   breathe_to[0], breathe_to[1], breathe_to[2],
                   breathe_period);
        fflush(stdout);
    }

    uint8_t report[REPORT_SIZE];
    long frame = 0;
    int rc = 0;

    for (;;) {
        if (stop_requested)
            break;
        if (frames != 0 && frame >= frames)
            break;

        uint8_t colors[N_ZONES][3];
        build_frame(colors, frame, reverse, color, logo_set,
                    logo, breathe_from, breathe_to, breathe_period, tail);

        if (dry_run) {
            build_report(report, colors, (uint8_t)brightness);
            printf("frame %ld: ", frame);
            for (int j = 0; j < REPORT_SIZE; j++)
                printf("%02x%s", report[j], j == REPORT_SIZE - 1 ? "\n" : " ");
            fflush(stdout);
        } else {
            build_report(report, colors, (uint8_t)brightness);
            ssize_t n;
            do {
                n = write(fd, report, REPORT_SIZE);
            } while (n < 0 && errno == EINTR && !stop_requested);
            if (n != REPORT_SIZE) {
                if (n < 0 && errno == EINTR && stop_requested)
                    break; /* interrupted by a stop signal: clean exit */
                fprintf(stderr, "error: write failed: %s (wrote %zd/%d bytes)\n",
                        n < 0 ? strerror(errno) : "short write (incomplete)",
                        n, REPORT_SIZE);
                rc = 1;
                break;
            }
        }

        frame++;
        if (!dry_run && speed_ms > 0) {
            int remaining = speed_ms;
            while (remaining > 0 && !stop_requested) {
                int slice = remaining > 50 ? 50 : remaining;
                sleep_ms(slice);
                remaining -= slice;
            }
        }
    }

    /* best-effort off on exit (device may already be gone) */
    if (!dry_run && fd >= 0) {
        build_off(report);
        (void)write(fd, report, REPORT_SIZE);
        close(fd);
    }

    if (rc != 0)
        return rc;
    if (stop_requested)
        printf("turbine-led: stopped\n");
    return 0;
}
