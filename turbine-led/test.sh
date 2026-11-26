#!/usr/bin/env bash
# Unit tests for turbine-led's report builder (uses --dry-run, no hardware).
# Expected reports are built from the documented protocol layout, the pinned
# tail formula out = (c * pct) / 100, and the breathing-logo sine wave at its
# exact, deterministic points (frame 0/period/4/period/2/3*period/4).
set -u

BIN="${BIN:-./turbine-led}"
fail=0

# scale a hex color RRGGBB by pct (truncating), mirroring scale_color()
scale() {
    local hex="$1" pct="$2"
    local r=$((16#${hex:0:2})) g=$((16#${hex:2:2})) b=$((16#${hex:4:2}))
    printf '%02x%02x%02x' $((r*pct/100)) $((g*pct/100)) $((b*pct/100))
}

# Build a 64-byte report string from parts:
#   brightness: hex byte
#   colors: 9 x RRGGBB (empty => all zeros)
mk_report() {
    local brightness="$1"; shift
    local -a b=()
    local i
    for ((i=0; i<64; i++)); do b[$i]="00"; done
    b[0]="01"; b[2]="12"; b[3]="01"; b[4]="01"; b[5]="01"
    b[48]="$brightness"; b[49]="0a"
    local z
    for ((z=0; z<9; z++)); do
        local c="${1:-000000}"
        b[$((8 + z*3))]="${c:0:2}"
        b[$((8 + z*3 + 1))]="${c:2:2}"
        b[$((8 + z*3 + 2))]="${c:4:2}"
        shift
    done
    printf '%s' "${b[*]}"
}

norm() { tr -d ' \n' | sed 's/\(..\)/\1 /g; s/ $//'; }

check() {
    local desc="$1" expected="$2" got="$3"
    if [ "$expected" = "$got" ]; then
        echo "PASS: $desc"
    else
        echo "FAIL: $desc"
        echo "  expected: $expected"
        echo "  got:      $got"
        fail=1
    fi
}

# extract the hex payload from a dry-run "frame N: ..." line
frame_hex() {
    sed -n 's/^frame [0-9]*: //p'
}

# scaled variants of the default comet color FF4500
HEAD=$(scale FF4500 100)   # ff4500
T1=$(scale FF4500 40)      # 661b00
T2=$(scale FF4500 15)      # 260a00
T3=$(scale FF4500 8)       # 140500

# comet zone patterns (9 colors, logo slot last) for the frames used below:
# C0: frames 0, 8, 16, 24 (head zone 0, tail1 zone 4, tail2 zone 3)
C0="$HEAD 000000 000000 $T2 $T1 000000 000000 000000"
# C4: frame 4 (head zone 2, tail1 zone 6, tail2 zone 1)
C4="000000 $T2 $HEAD 000000 000000 000000 $T1 000000"

# --- comet geometry (logo forced off so the ring math is isolated) ---

# frame 0 forward: head zone 0, tail1 zone 4, tail2 zone 3
exp=$(mk_report 64 $C0 000000 | norm)
got=$("$BIN" --dry-run --frames 1 --color FF4500 --logo off | frame_hex | norm)
check "frame 0 forward" "$exp" "$got"

# frame 1 forward: head zone 5, tail1 zone 0, tail2 zone 4
exp=$(mk_report 64 "$T1" 000000 000000 000000 "$T2" "$HEAD" 000000 000000 000000 | norm)
got=$("$BIN" --dry-run --frames 2 --color FF4500 --logo off | sed -n '2p' | frame_hex | norm)
check "frame 1 forward" "$exp" "$got"

# frame 0 reverse: head zone 0, tail1 zone 5, tail2 zone 1
exp=$(mk_report 64 "$HEAD" "$T2" 000000 000000 000000 "$T1" 000000 000000 000000 | norm)
got=$("$BIN" --dry-run --frames 1 --color FF4500 --reverse --logo off | frame_hex | norm)
check "frame 0 reverse" "$exp" "$got"

# tail 3: adds an 8% third tail zone (frame 0: head 0, tail1 4, tail2 3, tail3 7)
exp=$(mk_report 64 "$HEAD" 000000 000000 "$T2" "$T1" 000000 000000 "$T3" 000000 | norm)
got=$("$BIN" --dry-run --frames 1 --color FF4500 --tail 3 --logo off | frame_hex | norm)
check "frame 0 tail 3" "$exp" "$got"

# --- static logo (no breathe) ---

# custom static logo color (expected bytes are lowercase like the output)
exp=$(mk_report 64 $C0 ffffff | norm)
got=$("$BIN" --dry-run --frames 1 --color FF4500 --logo FFFFFF | frame_hex | norm)
check "custom logo" "$exp" "$got"

# logo off
exp=$(mk_report 64 $C0 000000 | norm)
got=$("$BIN" --dry-run --frames 1 --color FF4500 --logo off | frame_hex | norm)
check "logo off" "$exp" "$got"

# --- breathing logo (default bright green 00FF00 -> lime 80FF00, period 32) ---

# frame 0: phase 0 -> t=0 -> green
exp=$(mk_report 64 $C0 00ff00 | norm)
got=$("$BIN" --dry-run --frames 1 --color FF4500 | frame_hex | norm)
check "breathe frame 0 (green)" "$exp" "$got"

# frame 8: phase 8 = period/4 -> midpoint 40ff00
exp=$(mk_report 64 $C0 40ff00 | norm)
got=$("$BIN" --dry-run --frames 9 --color FF4500 | sed -n '9p' | frame_hex | norm)
check "breathe frame 8 (midpoint)" "$exp" "$got"

# frame 16: phase 16 = period/2 -> t=1 -> lime
exp=$(mk_report 64 $C0 80ff00 | norm)
got=$("$BIN" --dry-run --frames 17 --color FF4500 | sed -n '17p' | frame_hex | norm)
check "breathe frame 16 (lime)" "$exp" "$got"

# frame 24: phase 24 = 3*period/4 -> midpoint 40ff00 (phase is frame-based)
exp=$(mk_report 64 $C0 40ff00 | norm)
got=$("$BIN" --dry-run --frames 25 --color FF4500 | sed -n '25p' | frame_hex | norm)
check "breathe frame 24 (midpoint)" "$exp" "$got"

# custom endpoints FF0000 -> 00FF00
exp=$(mk_report 64 $C0 ff0000 | norm)
got=$("$BIN" --dry-run --frames 1 --color FF4500 --breathe-from FF0000 --breathe-to 00FF00 | frame_hex | norm)
check "breathe custom frame 0" "$exp" "$got"

exp=$(mk_report 64 $C0 808000 | norm)
got=$("$BIN" --dry-run --frames 9 --color FF4500 --breathe-from FF0000 --breathe-to 00FF00 | sed -n '9p' | frame_hex | norm)
check "breathe custom frame 8 (midpoint)" "$exp" "$got"

exp=$(mk_report 64 $C0 00ff00 | norm)
got=$("$BIN" --dry-run --frames 17 --color FF4500 --breathe-from FF0000 --breathe-to 00FF00 | sed -n '17p' | frame_hex | norm)
check "breathe custom frame 16" "$exp" "$got"

# valid custom period 8: frame 4 reaches "to" (lime), frame 8 back to "from" (green)
exp=$(mk_report 64 $C4 80ff00 | norm)
got=$("$BIN" --dry-run --frames 5 --color FF4500 --breathe-period 8 | sed -n '5p' | frame_hex | norm)
check "breathe period 8 frame 4 (lime)" "$exp" "$got"

exp=$(mk_report 64 $C0 00ff00 | norm)
got=$("$BIN" --dry-run --frames 9 --color FF4500 --breathe-period 8 | sed -n '9p' | frame_hex | norm)
check "breathe period 8 frame 8 (green)" "$exp" "$got"

# --- option validation ---

reject() {
    local desc="$1"; shift
    if "$@" >/dev/null 2>&1; then
        echo "FAIL: $desc"; fail=1
    else
        echo "PASS: $desc"
    fi
}

reject "invalid color rejected" "$BIN" --dry-run --frames 1 --color ZZ0000
reject "invalid brightness rejected" "$BIN" --dry-run --frames 1 --brightness 101
reject "invalid tail rejected" "$BIN" --dry-run --frames 1 --tail 4
reject "invalid breathe-from rejected" "$BIN" --dry-run --frames 1 --breathe-from ZZ0000
reject "invalid breathe-to rejected" "$BIN" --dry-run --frames 1 --breathe-to ZZ0000
reject "breathe-period 0 rejected" "$BIN" --dry-run --frames 1 --breathe-period 0
reject "breathe-period 2000 rejected" "$BIN" --dry-run --frames 1 --breathe-period 2000
reject "breathe-period 1 rejected" "$BIN" --dry-run --frames 1 --breathe-period 1
reject "breathe-period 3 (odd) rejected" "$BIN" --dry-run --frames 1 --breathe-period 3
reject "unknown option rejected" "$BIN" --bogus

# --breathe-* with --logo warns on stderr but still runs
out=$("$BIN" --dry-run --frames 1 --color FF4500 --logo FFFFFF --breathe-from FF0000 2>&1)
if echo "$out" | grep -q "ignored when --logo is set"; then
    echo "PASS: breathe+logo warning"
else
    echo "FAIL: breathe+logo warning"; fail=1
fi

exit $fail
