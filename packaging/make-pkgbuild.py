#!/usr/bin/env python3
"""Emit a self-contained Arch source recipe from the checked-in source files."""

from pathlib import Path

root = Path(__file__).resolve().parent.parent
files = [
    "CMakeLists.txt",
    "src/pcrview.cpp",
    "package/metadata.json",
    "package/contents/config/main.xml",
    "package/contents/config/config.qml",
    "package/contents/ui/main.qml",
    "package/contents/ui/configGeneral.qml",
    "tests/CMakeLists.txt",
    "tests/tst_pcrview.cpp",
    "LICENSE",
    "README.md",
    "assets/pcrview-banner.svg",
    "docs/README.md",
]

parts = ["""# PcrView: embedded source, no external source downloads.
pkgname=pcrview
pkgver=1.0.0
pkgrel=1
pkgdesc='Configurable TPM PCR desktop widget for KDE Plasma 6'
arch=('x86_64' 'aarch64')
license=('GPL-3.0-only')
depends=('libplasma' 'kconfig' 'kcoreaddons' 'kirigami' 'qt6-base' 'qt6-declarative' 'tpm2-tss')
makedepends=('cmake' 'ninja' 'extra-cmake-modules' 'pkgconf')
optdepends=('systemd: systemd-analyze JSON backend')
source=()
sha256sums=()

prepare() {
  mkdir -p "$srcdir/PcrView/"{src,tests,docs,assets}
  mkdir -p "$srcdir/PcrView/package/contents/"{ui,config}
"""]

for index, relative in enumerate(files):
    marker = f"PCRVIEW_SOURCE_{index}"
    content = (root / relative).read_text(encoding="utf-8")
    parts.append(f'\n  cat > "$srcdir/PcrView/{relative}" <<\'{marker}\'\n')
    parts.append(content)
    if not content.endswith("\n"):
        parts.append("\n")
    parts.append(marker + "\n")

parts.append("""}

build() {
  cmake -S "$srcdir/PcrView" -B "$srcdir/build" -G Ninja \\
    -DCMAKE_BUILD_TYPE=None -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=OFF
  cmake --build "$srcdir/build"
}

package() {
  DESTDIR="$pkgdir" cmake --install "$srcdir/build"
  install -Dm644 "$srcdir/PcrView/LICENSE" \\
    "$pkgdir/usr/share/licenses/$pkgname/LICENSE"
  install -Dm644 "$srcdir/PcrView/README.md" \\
    "$pkgdir/usr/share/doc/$pkgname/README.md"
  install -Dm644 "$srcdir/PcrView/assets/pcrview-banner.svg" \\
    "$pkgdir/usr/share/doc/$pkgname/assets/pcrview-banner.svg"
  install -Dm644 "$srcdir/PcrView/docs/README.md" \\
    "$pkgdir/usr/share/doc/$pkgname/docs/README.md"
}
""")

(root / "PKGBUILD").write_text("".join(parts), encoding="utf-8")
