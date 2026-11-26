# turbine-led

Rotating comet sweep animation for the **HP OMEN X 900** front chassis
lighting — the visual effect of an airplane turbine running.

Self-contained companion to [omenx900-led](../README.md) (same Nuvoton
`0416:e00c` USB HID controller, same 64-byte report protocol). It drives
the controller in a loop: a bright comet head sweeps clockwise around the
8 edge zones, leaving a dimming tail, while the center logo stays lit as
the hub.

> This directory is standalone: the root `omenx900-led` package does not
> reference it, and deleting this directory leaves the package untouched.
> The binary is installed manually to `~/bin` and run as a machine-global
> systemd service.

## Build & test

```sh
make          # gcc -O2 -Wall -o turbine-led turbine-led.c
make test     # dry-run unit tests (no hardware needed)
```

## Install

```sh
make install            # -> ~/bin/turbine-led
make install-service    # -> /etc/systemd/system/turbine-led.service
sudo systemctl enable --now turbine-led
```

The service runs as root for direct `/dev/hidraw` access and restarts on
failure. It retries device detection for 30 s at startup (boot-safe), so
no `udev-settle` dependency is needed.

Control it:

```sh
systemctl status turbine-led
systemctl restart turbine-led
systemctl stop turbine-led
systemctl disable --now turbine-led
```

## Usage

```sh
turbine-led                        # orange-red comet, clockwise, 100 ms/frame
turbine-led --color 00FFFF         # cyan comet
turbine-led --reverse              # counter-clockwise
turbine-led --speed 50             # faster (2.5 rev/s)
turbine-led --logo off             # hub off
turbine-led --dry-run --frames 3   # preview 3 frames, no hardware
```

| Option | Meaning | Default |
|--------|---------|---------|
| `-c, --color RRGGBB` | comet color | `FF4500` |
| `-l, --logo RRGGBB\|off` | steady hub color | 30% of color |
| `-s, --speed MS` | ms per frame | `100` |
| `-b, --brightness 0..100` | overall brightness | `100` |
| `-t, --tail N` | tail length 0..3 | `2` |
| `-d, --device PATH` | hidraw device | auto-detect |
| `-r, --reverse` | counter-clockwise | off |
| `-n, --dry-run` | print frames, no write | off |
| `-f, --frames N` | run N frames then exit (0 = forever) | `0` |
| `-w, --wait SEC` | device retry timeout | `30` |
| `-h, --help` | help | |

## How the effect works

The 8 edge zones form a ring around the center logo. Clockwise order
(alternating outer/inner edges):

```
0 (top) → 5 (right2) → 1 (right) → 6 (bottom2) → 2 (bottom) → 7 (left2)
        → 3 (left) → 4 (top2) → back to 0
```

Each frame lights the head at full color, the previous zones at 40% / 15%
/ 8% (truncating `(c * pct) / 100`), the logo as a steady hub, and turns
all other zones off. 8 frames per revolution.

## Notes

- The service keeps the animation running indefinitely, even at the login
  screen (machine-global). If the controller is absent it retries and
  loops; stop the service to disable.
- `--dry-run` with `--frames 0` prints forever — use `--frames N` to cap.
- Press Ctrl+C (or `systemctl stop`) to stop; the lights are turned off
  on exit.
- If the sweep direction looks wrong on your unit, use `--reverse`.

## License

MIT. Derived from the MIT-licensed [omenx900-led](../README.md).
