![CrossMX Reader banner](docs/images/crossmx-banner.svg)

# CrossMX Reader

A personal fork of [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader). It adds a few features I want on my own Xteink devices. It is meant to stay in sync with upstream CrossPoint: upstream changes are pulled in regularly, and fork changes are kept small and easy to merge.

## What this fork adds

**Reading Statistics**, on Home in every theme:

- **One statistics screen**: today, 7-day average, streak, a 12-week reading heat map and the all-time total. With a CrossPoint Sync account the figures also count your other readers; their data arrives with a sync, and this device always uses its local data, so nothing is counted twice. The refresh icon in the header starts a sync and shows the time of the last successful one; **Back** cancels it.
- **Timeline**: a journal of the last 12 weeks, one week at a time, with the reading time and books of each day. Select a book to open its **Book Stats**.
- **Reading Rhythm** and **Finished Books**, with **Book Stats** for each book.
- **Automatic Sync**: one setting for the syncs that start by themselves. At sleep, the reader sets its clock if needed, sends and fetches statistics and syncs the open book. It is on by default on the X4, which can also sync silently about every 3 hours of sleep. Off means no Wi-Fi for any of these.
- **Catching up at wake**: when the last sync is 3 hours old or more, a short page syncs for up to about 20 seconds and then opens your book or Home. If you read further on another device, the book moves there, with **Go back** in the reader menu, or you are asked first. The X3 has this page too, but it is untested there.
- **Sleep screen**: Display > Sleep Screen adds **Statistics**, **Custom + Statistics** and **Cover + Statistics**. The Statistics page includes a 12-week reading heat map.
- **Header date**: the long date beside the clock.

All rows show on every board. The X4 has no clock chip: its day figures are dated by Wi-Fi time or by a time set by hand on the Clock screen, and are marked "Estimated" until a Wi-Fi sync.

Reading statistics sit behind the build flag `CROSSMX_READING_STATS` ([src/readingstats/README.md](src/readingstats/README.md)). Updates from this fork sit behind `CROSSMX_FORK_OTA` ([docs/fork-upstream.md](docs/fork-upstream.md#updates-on-the-device)). Builds with both flags off behave like upstream, apart from the logo and name.

## Branches

| Branch | Purpose |
| --- | --- |
| `develop` | Read-only mirror of upstream CrossPoint `develop`. |
| `crossmx-development` | All fork work, merged on top of upstream. |
| `crossmx-releases` | The branch fork releases are built from. |

Fork work uses branches named `crossmx-*`. The checks run after an upstream merge are in [docs/fork-upstream.md](docs/fork-upstream.md).

## Releases

Download firmware from [Releases](https://github.com/elvisgastelum/crossmx-reader/releases):

- `crossmx-vX.Y.Z`: the first stable release on an upstream CrossPoint version, `X.Y.Z`.
- `crossmx-vX.Y.Z.N`: a later stable release on the same upstream version. A higher `N` is newer.
- `crossmx-dev-<commit>`: a development build. `<commit>` is the first 5 characters of the commit.

Each release has one `.bin` per device: `-x3-x4` for the X4 (the X3 uses the same image but is untested) and `-x4pro` for the X4 Pro. Flash it with `esptool` at offset `0x10000`, as in [Install firmware](#install-firmware) below. Check the download against the release's `-SHA256SUMS.txt` file.

The built-in update check offers newer stable releases of this fork, never upstream ones. `crossmx-v2.1.0` and older do not have this check, so flash a newer release by hand once. Development builds are never offered an update; flash those by hand too.

## Install firmware

You need a USB-C cable that carries data, Python 3.10 or newer and [`esptool`](https://github.com/espressif/esptool) 5:

```sh
pip install esptool
```

1. Download the `.bin` for your device and the `-SHA256SUMS.txt` file from [Releases](https://github.com/elvisgastelum/crossmx-reader/releases).
2. Download [`boot_app0.bin`](https://github.com/espressif/arduino-esp32/raw/master/tools/partitions/boot_app0.bin) into the same folder. It makes the device start the image you flash. Without it, a device that has updated over Wi-Fi can keep starting its old image.
3. Connect the device by USB-C and wake it. The port disappears while it sleeps.
4. Find the port: `ls /dev/cu.usbmodem*` on macOS, `ls /dev/ttyACM*` on Linux, or Device Manager (`COM3`, for example) on Windows.
5. Flash it. Change the port and the file name to yours.

X4 and X3 (ESP32-C3):

```sh
esptool --chip esp32c3 --port /dev/cu.usbmodem2101 --baud 921600 write-flash 0xe000 boot_app0.bin 0x10000 crossmx-v2.1.0.1-x3-x4.bin
```

X4 Pro (ESP32-S3):

```sh
esptool --chip esp32s3 --port /dev/cu.usbmodem2101 --baud 921600 write-flash 0xe000 boot_app0.bin 0x10000 crossmx-v2.1.0.1-x4pro.bin
```

6. Restart the device. The Settings screen shows the new version. Books, settings and reading positions are on the SD card, and flashing does not touch them.

Later stable releases arrive over Wi-Fi, through the update check in Settings.

To go back to upstream CrossPoint, flash an [upstream release](https://github.com/crosspoint-reader/crosspoint-reader/releases) the same way, or use the [CrossPoint web flasher](https://crosspointreader.com/#flash-tools). If the device no longer starts, see [docs/fix-bricked-xteink.md](docs/fix-bricked-xteink.md).

> **Warning: USB-locked devices.** Some Xteink units from third-party stores ship with USB flashing locked. The [Xteink Unlocker](https://crosspointreader.com/#unlock-tool) officially supports only CrossPoint and CrossInk, not this fork. Flashing other firmware on a locked unit can brick it or leave it stuck with no way back.

## Development

### Set up

You need Git, Python 3.10 or newer, and [pioarduino PlatformIO Core](https://github.com/pioarduino/platformio-core) or [VS Code with the pioarduino IDE](https://github.com/pioarduino/pioarduino-vscode-ide). The checks also need CMake 3.20 or newer and `clang-format` 21.

```sh
git clone --recursive https://github.com/elvisgastelum/crossmx-reader
cd crossmx-reader
```

If you cloned without `--recursive`, run `git submodule update --init --recursive`. If `pio` is not found, use `~/.platformio/penv/bin/pio`. Nix users can run `nix develop -f nix`.

### Build and flash

| Device | Development build | Release build |
| --- | --- | --- |
| X4 and X3 | `default` | `gh_release` |
| X4 Pro | `x4pro` | `x4pro-gh_release` |

```sh
pio run -e default              # build only
pio run -e default -t upload    # build and flash the connected device
```

The image is `.pio/build/<env>/firmware.bin`. Upload also writes the bootloader, the partition table and `boot_app0.bin`, so no extra file is needed. If it picks the wrong port, add `--upload-port <port>`.

To set the version of a release build, create `platformio.local.ini` (Git ignores it). Steps for cutting a release are in [docs/fork-upstream.md](docs/fork-upstream.md#releases).

```ini
[crosspoint]
version = crossmx-dev-02aea
```

### Read the serial log

```sh
python3 -m pip install pyserial colorama matplotlib
python3 scripts/debugging_monitor.py /dev/cu.usbmodem2101
```

### Check a change

```sh
./bin/clang-format-fix               # format
scripts/check_crossmx_hooks.sh       # fork hooks in upstream files
pio run -t unit-tests                # host tests
pio check -e default                 # static analysis
pio run -e default                   # X4 and X3 build
pio run -e x4pro                     # X4 Pro build
```

Pull requests target `crossmx-development`. The fork and size checks are in [docs/fork-upstream.md](docs/fork-upstream.md#fork-checks).

## Documentation

- [User guide](USER_GUIDE.md), [troubleshooting](docs/troubleshooting.md) and [SD card fonts](docs/sd-card-fonts.md)
- [Contributing docs](docs/contributing/README.md): architecture, workflow, testing and debugging
- [File formats](docs/file-formats.md) on the SD card and the [web server API](docs/webserver-endpoints.md)
- [Project scope](SCOPE.md)
- [Upstream README](https://github.com/crosspoint-reader/crosspoint-reader#readme): everything CrossPoint does and the devices it supports

## License

See [LICENSE](LICENSE). Each release includes a `LICENSE` file with the licenses of its dependencies.

This project is not affiliated with Xteink or any device manufacturer.
