#!/usr/bin/env bash
# Unit tests for the omenx900-led report builder (uses --dry-run).
# Expected reports are built from the documented protocol layout.
set -u

BIN="${BIN:-./omenx900-led}"
fail=0

# Build a 64-byte report string from parts:
#   header: mode, brightness, type
#   colors: 9 x RRGGBB (empty => all zeros)
mk_report() {
    local mode="$1" brightness="$2" type="$3"; shift 3
    local -a b=()
    local i
    for ((i=0; i<64; i++)); do b[$i]="00"; done
    b[0]="01"; b[2]="12"; b[3]="$mode"; b[4]="01"; b[5]="01"
    b[48]="$brightness"; b[49]="$type"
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

# off: mode 0x05, type 0x00, no colors
exp=$(mk_report 05 00 00 | norm)
got=$("$BIN" --dry-run off | sed -n '2,5p' | norm)
check "off report" "$exp" "$got"

# static red 100%: mode 0x01, 9x ff0000, brightness 0x64, type 0x0a
exp=$(mk_report 01 64 0a ff0000 ff0000 ff0000 ff0000 ff0000 ff0000 ff0000 ff0000 ff0000 | norm)
got=$("$BIN" --dry-run static FF0000 | sed -n '2,5p' | norm)
check "static red report" "$exp" "$got"

# zone logo (8) purple 100%: only zone 8 = ff00ff
exp=$(mk_report 01 64 0a 000000 000000 000000 000000 000000 000000 000000 000000 ff00ff | norm)
got=$("$BIN" --dry-run zone logo FF00FF | sed -n '2,5p' | norm)
check "zone logo report" "$exp" "$got"

# zone 3 yellow 50%: only zone 3 = ffff00, brightness 0x32
exp=$(mk_report 01 32 0a 000000 000000 000000 ffff00 000000 000000 000000 000000 000000 | norm)
got=$("$BIN" --dry-run zone 3 FFFF00 50 | sed -n '2,5p' | norm)
check "zone 3 report" "$exp" "$got"

# zones all distinct
exp=$(mk_report 01 64 0a ff0000 00ff00 0000ff ffff00 00ffff ff00ff ffffff ff8000 8000ff | norm)
got=$("$BIN" --dry-run zones FF0000 00FF00 0000FF FFFF00 00FFFF FF00FF FFFFFF FF8000 8000FF | sed -n '2,5p' | norm)
check "zones report" "$exp" "$got"

# invalid color rejected
if "$BIN" --dry-run static ZZ0000 >/dev/null 2>&1; then
    echo "FAIL: invalid color should be rejected"; fail=1
else
    echo "PASS: invalid color rejected"
fi

# invalid zone rejected
if "$BIN" --dry-run zone 99 FF0000 >/dev/null 2>&1; then
    echo "FAIL: invalid zone should be rejected"; fail=1
else
    echo "PASS: invalid zone rejected"
fi

# invalid zone name rejected
if "$BIN" --dry-run zone bogus FF0000 >/dev/null 2>&1; then
    echo "FAIL: invalid zone name should be rejected"; fail=1
else
    echo "PASS: invalid zone name rejected"
fi

# invalid brightness rejected
if "$BIN" --dry-run static FF0000 abc >/dev/null 2>&1; then
    echo "FAIL: invalid brightness should be rejected"; fail=1
else
    echo "PASS: invalid brightness rejected"
fi

# negative brightness rejected
if "$BIN" --dry-run static FF0000 -5 >/dev/null 2>&1; then
    echo "FAIL: negative brightness should be rejected"; fail=1
else
    echo "PASS: negative brightness rejected"
fi

# misplaced --dry-run after the command must NOT silently write: it is
# parsed as brightness and rejected (would otherwise write at brightness 0)
if "$BIN" --dry-run static FF0000 --dry-run >/dev/null 2>&1; then
    echo "FAIL: misplaced --dry-run should be rejected, not silently accepted"; fail=1
else
    echo "PASS: misplaced --dry-run rejected"
fi

# 'off' takes no arguments
if "$BIN" --dry-run off FF0000 >/dev/null 2>&1; then
    echo "FAIL: 'off' with args should be rejected"; fail=1
else
    echo "PASS: 'off' with args rejected"
fi

exit $fail
