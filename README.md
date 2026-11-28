# OneKVM Minecraft (Cuberite) extension

English | [简体中文](README.zh-CN.md)

Runs a [Cuberite](https://cuberite.org/) Minecraft server on the OneKVM
device. Cuberite speaks Minecraft 1.8–1.12.2. World data lives in the
extension data directory. This is a device-side game server; it does not
replace HDMI capture of the attached PC.

NanoKVM has 256 MiB of RAM and a 64 MiB machine-wide extension budget.
This extension admits 20 MiB and caps the worker at 64 MiB / 60% CPU.
Keep view distance at 4 and at most two players.

> **Packaging:** this repository is source only. Formal IPK packages are
> built by `onekvm-distro`. Cuberite is not part of the default image.

## Features

- Grass-block plugin icon (`web/minecraft.svg`)
- Live server log on the plugin page
- Enable or disable the server from the plugin page
- Configurable listen port, player cap, view distance, and online mode
- One overworld, Core plugin only, spawn pregeneration off
- World and `settings.ini` persist under `$ONEKVM_EXTENSION_DATA`

Installing the package grants continuous access to userdata for world saves.
On NanoKVM, the automatic storage policy keeps the userdata volume writable
while this package is installed. A read-only userdata volume prevents startup.
Stopping or restarting the server waits for pending saves. A failed save
or a stop timeout is reported by the extension host.

## Build

Host tests do not need the Cuberite tree:

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

The OpenEmbedded recipe builds Cuberite and installs it as `server/Cuberite`.
SG2002 builds inherit `-mno-fence-tso` from `onekvm-extension.bbclass`.

## Install and enable

The package name is `onekvm-extension-minecraft-cuberite`. Install the IPK, then:

```sh
onekvm-extension enable minecraft-cuberite
onekvm-extension disable minecraft-cuberite
```

Connect a 1.12.2 (or 1.8–1.12.2) client to the device address on the
configured port (default 25565).

## License

GNU General Public License v3.0, see [LICENSE](LICENSE). Cuberite is
Apache-2.0; see [LICENSES/Cuberite-Apache-2.0.txt](LICENSES/Cuberite-Apache-2.0.txt).
