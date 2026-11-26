# omenx900-led

Control the **HP OMEN X 900** front chassis lighting (9 programmable zones) from
Linux. Talks directly to the internal Nuvoton (Winbond) USB HID lighting
controller (`0416:e00c` "LED Control") via `/dev/hidrawN`.

No vendor software, no runtime dependencies beyond libc.

## Hardware

The OMEN X 900's front lighting is driven by a Nuvoton USB HID controller board
(`0416:e00c`) plugged into an internal USB 2.0 header. It exposes a 63-byte
output report (report ID 1) and drives 9 zones. The protocol was reverse
engineered from HP's OMEN Control (`sp76866.exe` / `HPOmenControlHost.exe`).

The case is a cube standing on one edge, seen as a diamond of 4 sub-diamonds.
Each panel's edges light up in pairs:

| Zone | Name    | Physical position                       |
|------|---------|-----------------------------------------|
| 0    | top     | top edges of the top diamond            |
| 1    | right   | right edges of the right diamond        |
| 2    | bottom  | bottom edges of the bottom diamond      |
| 3    | left    | left edges of the left diamond          |
| 4    | top2    | bottom edges of the top diamond         |
| 5    | right2  | left edges of the right diamond         |
| 6    | bottom2 | top edges of the bottom diamond         |
| 7    | left2   | right edges of the left diamond         |
| 8    | logo    | Omen logo (center)                      |

## Install

```sh
# from this directory
makepkg -si
# or build+install the PKGBUILD
```

The package installs `/usr/bin/omenx900-led` and a udev rule
(`90-omenx900-led.rules`) that grants the active seat user access to the hidraw
node via logind `uaccess` — no sudo needed after a re-login (or
`udevadm trigger`).

## Usage

```sh
omenx900-led map                          # show the physical zone layout
omenx900-led off                          # turn off all zones
omenx900-led static RRGGBB [BRIGHT]       # set all 9 zones to one color
omenx900-led all RRGGBB [BRIGHT]          # alias of static
omenx900-led zone <N|NAME> RRGGBB [BR]    # set one zone (all other zones go off)
omenx900-led zones C0..C8 [BRIGHT]        # set each zone to its own color
omenx900-led --dry-run <cmd>              # print the report without writing
```

Brightness is 0..100 (default 100). Colors are hex `RRGGBB`.

> **Note:** the tool is stateless and always writes a full report, so
> `omenx900-led zone <N> <color>` sets that zone and turns **all other zones off**.
> Use `omenx900-led zones C0..C8` to set several zones at once.

Examples:

```sh
omenx900-led off
omenx900-led static 00FF00            # all green
omenx900-led zone logo FF00FF         # logo purple (all other zones off)
omenx900-led zone top FF0000          # top edges red (all other zones off)
omenx900-led zones FF0000 00FF00 0000FF FFFF00 00FFFF FF00FF FFFFFF FF8000 8000FF
```

## Protocol

64-byte write to `/dev/hidrawN`:

```
[0]  = 0x01                       report ID
[1]  = 0x00
[2]  = 0x12                       command (set)
[3]  = mode  0x01 static, 0x02 color loop, 0x03 sys vitals,
             0x04 audio, 0x05 off
[4]  = 0x01
[5]  = 0x01
[6..7] = 0x00
[8..34] = 9 x RGB (zone 0..8)     R,G,B per zone
[35..47] = 0x00
[48] = brightness 0..100
[49] = type  0x0a static, 0x04 sysmon, 0x02 audio, 0x00 off
[50..63] = 0x00
```

## Notes / safety

- The controller holds its last-set state in firmware; the tool sets it from
  Linux. There is no "power off" beyond sending the off report.
- The protocol was reverse engineered; use at your own risk (low risk — it only
  sets LED colors).
- OpenRGB does **not** support this controller (its HP Omen driver targets the
  newer TracerLED `103c:84fd` used in 30L/25L/45L/40L/35L/Obelisk desktops).
