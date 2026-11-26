# Maintainer: me-teorick <me-teorick@users.noreply.github.com>
pkgname=omenx900-led
pkgver=1.0.0
pkgrel=2
pkgdesc="Control the HP OMEN X 900 front chassis lighting (9 zones) via the Nuvoton 0416:e00c USB HID controller"
arch=('x86_64')
license=('MIT')
depends=('glibc')
makedepends=('gcc')
source=("omenx900-led.c" "90-omenx900-led.rules" "README.md" "test.sh")
sha256sums=('SKIP'
            'SKIP'
            'SKIP'
            'SKIP')

build() {
    gcc -O2 -Wall -o omenx900-led omenx900-led.c
}

check() {
    BIN="$PWD/omenx900-led" ./test.sh
}

package() {
    install -Dm755 omenx900-led "${pkgdir}/usr/bin/omenx900-led"
    install -Dm644 90-omenx900-led.rules \
        "${pkgdir}/usr/lib/udev/rules.d/90-omenx900-led.rules"
    install -Dm644 README.md \
        "${pkgdir}/usr/share/doc/${pkgname}/README.md"
}
