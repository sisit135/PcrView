# PcrView documentation

## Configure the widget

Right-click PcrView and open its settings. Choose the PCRs and hash bank, then
adjust the icon, label, digest length, and refresh interval. Enter PCR indices
from 0 to 23 as a comma- or space-separated list. Set the refresh interval to
`0` to refresh manually from the right-click menu. Hover over the widget to see
the full digests.

### PCR backends

| Backend | When to use it |
| --- | --- |
| Automatic | Start here. PcrView reads Linux TPM sysfs first, then falls back to TPM2-TSS. |
| Linux TPM sysfs | Read PCR measurements exposed by the kernel. The default TPM directory is `/sys/class/tpm/tpm0`. |
| TPM2-TSS | Read directly through the TPM2-TSS API. Give your session access to the configured TPM device, which defaults to `/dev/tpmrm0`. |
| systemd-analyze JSON | Use the JSON output of `systemd-analyze pcrs`. systemd chooses its own hash bank. Use sysfs or TPM2-TSS to select a bank explicitly. |

If PcrView displays **TPM not found**, check that a TPM is available and enabled
in the machine’s firmware. PcrView highlights all-zero digests and links to
[fwupd’s guidance on empty PCRs](https://fwupd.github.io/libfwupdplugin/hsi.html#empty-pcr-in-tpm).

## Get development builds

Download packages from a successful **Build packages** run in
[GitHub Actions](https://github.com/sisit135/PcrView/actions/workflows/packages.yml).
On Arch, you can also build from the included `PKGBUILD` with `makepkg -si`.

## Verify release provenance

Pushing the `v1.0` tag builds version `1.0.0` and publishes the release after
GitHub attests the binary packages, Arch source archive, and `PKGBUILD`.
Verify a downloaded file with the GitHub CLI. Substitute the filename to check
another release asset.

```sh
gh attestation verify ./pcrview_1.0.0-1_amd64.deb \
  --repo sisit135/PcrView \
  --signer-workflow sisit135/PcrView/.github/workflows/packages.yml \
  --source-ref refs/tags/v1.0
```

## Build from source

Install CMake, Ninja, ECM, pkg-config, and the development libraries for Qt 6,
KDE Frameworks 6, libplasma, and TPM2-TSS. From the project directory, run:

```sh
cmake -S . -B build -G Ninja -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=OFF
cmake --build build
```

To run the integration tests, configure with `-DBUILD_TESTING=ON`, build, and
run `ctest --test-dir build --output-on-failure`.

Regenerate the standalone Arch recipe after changing its embedded files:

```sh
python3 packaging/make-pkgbuild.py
```
