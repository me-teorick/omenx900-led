/*
 * omenx900-led - Control the HP OMEN X 900 front chassis lighting (9 zones)
 *
 * The lighting controller is a Nuvoton (Winbond) USB HID device
 * 0416:e00c "LED Control". The protocol (reverse-engineered from the
 * Windows OMEN Control sp76866.exe / HPOmenControlHost.exe) is:
 *
 *   64-byte write to /dev/hidrawN:
 *     [0] = 0x01                      report ID
 *     [1] = 0x00
 *     [2] = 0x12                      command (set)
 *     [3] = mode  0x01 static, 0x02 color loop, 0x03 sys vitals,
 *                  0x04 audio, 0x05 off
 *     [4] = 0x01
 *     [5] = 0x01
 *     [6..7] = 0x00
 *     [8..34] = 9 x RGB (zone 0..8)   R,G,B per zone
 *     [35..47] = 0x00
 *     [48] = brightness 0..100
 *     [49] = type  0x0a static, 0x04 sysmon, 0x02 audio, 0x00 off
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

#define VENDOR_ID  0x0416
#define PRODUCT_ID 0xe00c

#define REPORT_SIZE 64
#define N_ZONES     9

/* 64-byte write buffer */
static uint8_t report[REPORT_SIZE];

static void build_header(uint8_t mode, uint8_t brightness, uint8_t type)
{
    memset(report, 0, sizeof(report));
    report[0] = 0x01;        /* report ID */
    report[2] = 0x12;        /* command: set */
    report[3] = mode;        /* mode */
    report[4] = 0x01;
    report[5] = 0x01;
    report[48] = brightness; /* brightness 0..100 */
    report[49] = type;       /* type */
}

/* set zone (0..8) to RGB */
static void set_zone(int zone, uint8_t r, uint8_t g, uint8_t b)
{
    if (zone < 0 || zone >= N_ZONES)
        return;
    report[8 + zone * 3 + 0] = r;
    report[8 + zone * 3 + 1] = g;
    report[8 + zone * 3 + 2] = b;
}

/* zone name aliases (OMEN X 900 cube = diamond with 4 sub-diamonds) */
static const char *zone_names[N_ZONES] = {
    "top",    /* 0: top edges of the top diamond */
    "right",  /* 1: right edges of the right diamond */
    "bottom", /* 2: bottom edges of the bottom diamond */
    "left",   /* 3: left edges of the left diamond */
    "top2",   /* 4: bottom edges of the top diamond */
    "right2", /* 5: left edges of the right diamond */
    "bottom2",/* 6: top edges of the bottom diamond */
    "left2",  /* 7: right edges of the left diamond */
    "logo",   /* 8: Omen logo (center) */
};

static const char *zone_desc[N_ZONES] = {
    "top edges of the top diamond",
    "right edges of the right diamond",
    "bottom edges of the bottom diamond",
    "left edges of the left diamond",
    "bottom edges of the top diamond",
    "left edges of the right diamond",
    "top edges of the bottom diamond",
    "right edges of the left diamond",
    "Omen logo (center)",
};

static int parse_zone(const char *s)
{
    char *end;
    long n;
    int i;
    if (!s || !*s)
        return -1;
    if (s[0] < '0' || s[0] > '9')
        goto names;
    n = strtol(s, &end, 10);
    if (*end == '\0' && n >= 0 && n < N_ZONES)
        return (int)n;
names:
    for (i = 0; i < N_ZONES; i++)
        if (!strcmp(s, zone_names[i]))
            return i;
    return -1;
}

static void list_zones(void)
{
    for (int i = 0; i < N_ZONES; i++)
        printf("zone %d (%-7s): %s\n", i, zone_names[i], zone_desc[i]);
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
    /* /dev/hidrawN -> /sys/class/hidraw/hidrawN */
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

static void print_report(void)
{
    int i;
    printf("report (%d bytes):", REPORT_SIZE);
    for (i = 0; i < REPORT_SIZE; i++) {
        if (i % 16 == 0)
            printf("\n  ");
        printf("%02x ", report[i]);
    }
    printf("\n");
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

static void usage(const char *argv0)
{
    fprintf(stderr,
        "Usage: %s [options] <command>\n"
        "\n"
        "Commands:\n"
        "  off                          turn off all zones\n"
        "  static <RRGGBB> [BRIGHTNESS] set all 9 zones to one color\n"
        "  all <RRGGBB> [BRIGHTNESS]    set all zones to one color (alias of static)\n"
        "  zone <N|NAME> <RRGGBB> [BR]  set one zone (all other zones go off)\n"
        "  zones <C0>..<C8> [BRIGHT]    set each of the 9 zones to its own color\n"
        "  map                          list the physical zone layout\n"
        "\n"
        "Zone names: top, right, bottom, left, top2, right2, bottom2, left2, logo\n"
        "(see 'map' for the physical position of each).\n"
        "\n"
        "Note: 'zone' sets only the named zone and turns all other zones off;\n"
        "use 'zones' to set several zones at once.\n"
        "\n"
        "Options:\n"
        "  -d, --device <path>   use this hidraw device (default: auto-detect)\n"
        "  -n, --dry-run         print the report without writing\n"
        "  -h, --help            show this help\n"
        "\n"
        "Brightness is 0..100 (default 100). Colors are hex RRGGBB.\n",
        argv0);
}

int main(int argc, char **argv)
{
    const char *devpath = NULL;
    int dry_run = 0;
    int i;
    int brightness = 100;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-d") || !strcmp(argv[i], "--device")) {
            if (i + 1 >= argc) { usage(argv[0]); return 2; }
            devpath = argv[++i];
        } else if (!strcmp(argv[i], "-n") || !strcmp(argv[i], "--dry-run")) {
            dry_run = 1;
        } else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            usage(argv[0]);
            return 0;
        } else {
            break;
        }
    }

    if (i >= argc) {
        usage(argv[0]);
        return 2;
    }
    const char *cmd = argv[i];

    if (!strcmp(cmd, "off")) {
        if (i + 1 < argc) {
            fprintf(stderr, "error: 'off' takes no arguments\n");
            return 2;
        }
        build_header(0x05, 0, 0x00);
    } else if (!strcmp(cmd, "map")) {
        list_zones();
        return 0;
    } else if (!strcmp(cmd, "static") || !strcmp(cmd, "all")) {
        uint8_t r, g, b;
        if (i + 1 >= argc) { usage(argv[0]); return 2; }
        if (parse_hex_color(argv[i + 1], &r, &g, &b) != 0) {
            fprintf(stderr, "invalid color: %s (expected RRGGBB)\n", argv[i + 1]);
            return 2;
        }
        if (i + 2 < argc) {
            if (parse_brightness(argv[i + 2], &brightness) != 0) {
                fprintf(stderr, "invalid brightness: %s (expected 0..100)\n",
                        argv[i + 2]);
                return 2;
            }
        }
        build_header(0x01, (uint8_t)brightness, 0x0a);
        for (int z = 0; z < N_ZONES; z++)
            set_zone(z, r, g, b);
    } else if (!strcmp(cmd, "zone")) {
        uint8_t r, g, b;
        int zone;
        if (i + 2 >= argc) { usage(argv[0]); return 2; }
        zone = parse_zone(argv[i + 1]);
        if (zone < 0) {
            fprintf(stderr, "invalid zone: %s (0-8 or name, see 'map')\n", argv[i + 1]);
            return 2;
        }
        if (parse_hex_color(argv[i + 2], &r, &g, &b) != 0) {
            fprintf(stderr, "invalid color: %s (expected RRGGBB)\n", argv[i + 2]);
            return 2;
        }
        if (i + 3 < argc) {
            if (parse_brightness(argv[i + 3], &brightness) != 0) {
                fprintf(stderr, "invalid brightness: %s (expected 0..100)\n",
                        argv[i + 3]);
                return 2;
            }
        }
        build_header(0x01, (uint8_t)brightness, 0x0a);
        set_zone(zone, r, g, b);
    } else if (!strcmp(cmd, "zones")) {
        uint8_t r, g, b;
        if (i + N_ZONES >= argc) {
            fprintf(stderr, "error: 'zones' needs %d colors (zone 0..8)\n", N_ZONES);
            return 2;
        }
        if (i + N_ZONES + 1 < argc) {
            if (parse_brightness(argv[i + N_ZONES + 1], &brightness) != 0) {
                fprintf(stderr, "invalid brightness: %s (expected 0..100)\n",
                        argv[i + N_ZONES + 1]);
                return 2;
            }
        }
        build_header(0x01, (uint8_t)brightness, 0x0a);
        for (int z = 0; z < N_ZONES; z++) {
            if (parse_hex_color(argv[i + 1 + z], &r, &g, &b) != 0) {
                fprintf(stderr, "invalid color for zone %d: %s (expected RRGGBB)\n",
                        z, argv[i + 1 + z]);
                return 2;
            }
            set_zone(z, r, g, b);
        }
    } else {
        fprintf(stderr, "unknown command: %s\n", cmd);
        usage(argv[0]);
        return 2;
    }

    if (dry_run) {
        print_report();
        return 0;
    }

    char auto_dev[128];
    if (!devpath) {
        if (find_hidraw(auto_dev, sizeof(auto_dev)) != 0) {
            fprintf(stderr, "error: could not find hidraw device for "
                    "%04x:%04x\n", VENDOR_ID, PRODUCT_ID);
            return 1;
        }
        devpath = auto_dev;
    } else if (verify_device(devpath) != 0) {
        fprintf(stderr, "error: %s is not the %04x:%04x lighting controller\n",
                devpath, VENDOR_ID, PRODUCT_ID);
        return 1;
    }

    int fd = open(devpath, O_WRONLY);
    if (fd < 0) {
        fprintf(stderr, "error: cannot open %s: %s\n",
                devpath, strerror(errno));
        return 1;
    }

    ssize_t n = write(fd, report, REPORT_SIZE);
    if (n != REPORT_SIZE) {
        fprintf(stderr, "error: write failed: %s (wrote %zd/%d bytes)\n",
                n < 0 ? strerror(errno) : "short write (incomplete)",
                n, REPORT_SIZE);
        close(fd);
        return 1;
    }
    close(fd);
    printf("ok: %s\n", cmd);
    return 0;
}
