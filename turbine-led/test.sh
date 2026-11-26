#!/usr/bin/env bash
# Unit tests for turbine-led's report builder (uses --dry-run, no hardware).
# Expected reports are built from the documented protocol layout and the
# pinned tail formula: out = (c * pct) / 100 (truncating integer math).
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

# scaled variants of the default color FF4500
HEAD=$(scale FF4500 100)   # ff4500
T1=$(scale FF4500 40)      # 661b00
T2=$(scale FF4500 15)      # 260a00
LOGO=$(scale FF4500 30)    # 4c1400

# frame 0 forward: head zone 0, tail1 zone 4, tail2 zone 3, logo zone 8
exp=$(mk_report 64 "$HEAD" 000000 000000 "$T2" "$T1" 000000 000000 000000 "$LOGO" | norm)
got=$("$BIN" --dry-run --frames 1 --color FF4500 | frame_hex | norm)
check "frame 0 forward" "$exp" "$got"

# frame 1 forward: head zone 5, tail1 zone 0, tail2 zone 4
exp=$(mk_report 64 "$T1" 000000 000000 000000 "$T2" "$HEAD" 000000 000000 "$LOGO" | norm)
got=$("$BIN" --dry-run --frames 2 --color FF4500 | sed -n '2p' | frame_hex | norm)
check "frame 1 forward" "$exp" "$got"

# frame 0 reverse: head zone 0, tail1 zone 5, tail2 zone 1
exp=$(mk_report 64 "$HEAD" "$T2" 000000 000000 000000 "$T1" 000000 000000 "$LOGO" | norm)
got=$("$BIN" --dry-run --frames 1 --color FF4500 --reverse | frame_hex | norm)
check "frame 0 reverse" "$exp" "$got"

# custom logo color and logo off (expected bytes are lowercase like the output)
exp=$(mk_report 64 "$HEAD" 000000 000000 "$T2" "$T1" 000000 000000 000000 ffffff | norm)
got=$("$BIN" --dry-run --frames 1 --color FF4500 --logo FFFFFF | frame_hex | norm)
check "custom logo" "$exp" "$got"

exp=$(mk_report 64 "$HEAD" 000000 000000 "$T2" "$T1" 000000 000000 000000 000000 | norm)
got=$("$BIN" --dry-run --frames 1 --color FF4500 --logo off | frame_hex | norm)
check "logo off" "$exp" "$got"

# tail 3: adds an 8% third tail zone (frame 0: head 0, tail1 4, tail2 3, tail3 7)
T3=$(scale FF4500 8)      # 140500
exp=$(mk_report 64 "$HEAD" 000000 000000 "$T2" "$T1" 000000 000000 "$T3" "$LOGO" | norm)
got=$("$BIN" --dry-run --frames 1 --color FF4500 --tail 3 | frame_hex | norm)
check "frame 0 tail 3" "$exp" "$got"

# invalid color rejected
if "$BIN" --dry-run --frames 1 --color ZZ0000 >/dev/null 2>&1; then
    echo "FAIL: invalid color should be rejected"; fail=1
else
    echo "PASS: invalid color rejected"
fi

# invalid brightness rejected
if "$BIN" --dry-run --frames 1 --brightness 101 >/dev/null 2>&1; then
    echo "FAIL: invalid brightness should be rejected"; fail=1
else
    echo "PASS: invalid brightness rejected"
fi

# invalid tail rejected
if "$BIN" --dry-run --frames 1 --tail 4 >/dev/null 2>&1; then
    echo "FAIL: invalid tail should be rejected"; fail=1
else
    echo "PASS: invalid tail rejected"
fi

# unknown option rejected
if "$BIN" --bogus >/dev/null 2>&1; then
    echo "FAIL: unknown option should be rejected"; fail=1
else
    echo "PASS: unknown option rejected"
fi

exit $fail
