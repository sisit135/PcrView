#!/usr/bin/env bash
set -euo pipefail

# Run in an isolated archlinux:base-devel container with /project mounted read-only.
# libalpm uses its compiled-in CA path rather than CURL_CA_BUNDLE.
if [[ -f /run/combined-ca.crt ]]; then
  cp /run/combined-ca.crt /etc/ssl/cert.pem
fi
pacman -Syu --noconfirm --needed \
  cmake ninja extra-cmake-modules pkgconf libplasma kcoreaddons kirigami \
  qt6-base qt6-declarative tpm2-tss

pacman -Q libplasma qt6-base qt6-declarative kcoreaddons tpm2-tss
cmake -S /project -B /work/build -G Ninja \
  -DCMAKE_BUILD_TYPE=None -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=ON
cmake --build /work/build --parallel 2
DESTDIR=/work/stage cmake --install /work/build
ctest --test-dir /work/build --output-on-failure
