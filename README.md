# PcrView

PcrView displays selected TPM PCR digests on the KDE Plasma 6 desktop. Configure the PCRs, hash bank, icon, label, digest length, and update interval. Right-click the widget and choose **Refresh** for a manual read. The tooltip shows full digests.

PcrView reads Linux TPM sysfs by default and falls back to the TPM2-TSS API. You can also select `systemd-analyze` JSON in the widget settings. The TPM2-TSS backend needs access to the configured TPM device.

## Install

Download a package from a successful **Build packages** run under GitHub **Actions**. Install it on the matching distribution, then add **PcrView** from Plasma’s **Add Widgets** menu.

- Arch Linux x86_64: `sudo pacman -U ./pcrview-*.pkg.tar.zst`. To build from the included `PKGBUILD`, run `makepkg -si`.
- Debian 13 amd64: `sudo apt install ./pcrview_*.deb`.

## Build from source

With Qt 6, KDE Frameworks 6, libplasma, TPM2-TSS development files, ECM, pkg-config, and Ninja installed:

```sh
cmake -S . -B build -G Ninja -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=OFF
cmake --build build
```

For the offscreen integration tests, configure with `-DBUILD_TESTING=ON`, build,
and run `ctest --test-dir build --output-on-failure`.

Regenerate the standalone Arch recipe after editing its embedded source with `python3 packaging/make-pkgbuild.py`.

## License

[GNU General Public License v3.0 only](LICENSE).
