# turbine-led

Rotating comet sweep animation for the **HP OMEN X 900** front chassis
lighting — the visual effect of an airplane turbine running.

Self-contained companion to [omenx900-led](../README.md) (same Nuvoton
`0416:e00c` USB HID controller, same 64-byte report protocol). It drives
the controller in a loop: a bright comet head sweeps clockwise around the
8 edge zones, leaving a dimming tail, while the center logo breathes —
a sine-wave color cycle from bright green to lime and back, at a quarter
of the turbine's pace (one full breath every four revolutions).

> This directory is standalone: the root `omenx900-led` package does not
> reference it, and deleting this directory leaves the package untouched.
> The binary is installed manually to `~/bin` and run as a machine-global
> systemd service.

## Build & test

```sh
make          # gcc -O2 -Wall -o turbine-led turbine-led.c -lm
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
turbine-led                        # orange-red comet, breathing green->lime logo
turbine-led --color 00FFFF         # cyan comet
turbine-led --reverse              # counter-clockwise
turbine-led --speed 50             # faster (2.5 rev/s)
turbine-led --logo FFFFFF          # static white hub (no breathe)
turbine-led --logo off             # hub off
turbine-led --breathe-to 00FFFF    # breathe to cyan instead of lime
turbine-led --breathe-period 8     # breathe at the turbine's pace (1x)
turbine-led --dry-run --frames 3   # preview 3 frames, no hardware
```

| Option | Meaning | Default |
|--------|---------|---------|
| `-c, --color RRGGBB` | comet color | `FF4500` |
| `-l, --logo RRGGBB\|off` | static hub color, or off | breathe |
| `--breathe-from RRGGBB` | breathe start color | `00FF00` (green) |
| `--breathe-to RRGGBB` | breathe end color | `80FF00` (lime) |
| `--breathe-period N` | breathe cycle in frames (even, 2..1024) | `32` (4x revolution) |
| `-s, --speed MS` | ms per frame | `200` |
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
/ 8% (truncating `(c * pct) / 100`), and turns all other edge zones off.
8 frames per revolution.

The logo breathes on a sine wave: `t = (1 - cos(2*pi*phase/period)) / 2`,
then `out = lerp(from, to, t)`. With the default period of 32 frames the
logo reaches green at frame 0, the exact midpoint at frames 8 and 24, and
lime at frame 16 — one full breathe every 4 revolutions. `--breathe-period`
must be even so both endpoints are reached each cycle.

## Notes

- The service keeps the animation running indefinitely, even at the login
  screen (machine-global). If the controller is absent it retries and
  loops; stop the service to disable.
- `--dry-run` with `--frames 0` prints forever — use `--frames N` to cap.
- Press Ctrl+C (or `systemctl stop`) to stop; the lights are turned off
  on exit.
- If the sweep direction looks wrong on your unit, use `--reverse`.
- `--breathe-*` options apply only in the default breathe mode; they are
  ignored (with a warning) when `--logo` sets a static color or `off`.

## License

MIT. Derived from the MIT-licensed [omenx900-led](../README.md).
