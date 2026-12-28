# EdgeMark for Omarchy

Markdown notes that slide in from the screen edge, built with C++ and Qt Quick, with an icon for the Omarchy bar. Based on [EdgeMark for macOS](https://github.com/Ender-Wang/EdgeMark).

## Install

Install the packages the app needs:

```bash
sudo pacman -S --needed hunspell layer-shell-qt libsodium qt6-base qt6-declarative qt6-svg qt6-webengine
```

Download the `arch-x86_64.tar.gz` file from the [latest release](https://github.com/jonaprieto/omarchy-edgemark/releases/latest) and unpack it into `~/.local`:

```bash
tar -xzf edgemark-*-arch-x86_64.tar.gz -C ~/.local
```

Open EdgeMark from the launcher, or run `edgemark`. GitHub sync also needs `github-cli`, signed in with `gh auth login`.

## Add the bar icon

The icon opens or closes the panel. The app comes with it, so link it once:

```bash
ln -sfn ~/.local/share/edgemark/omarchy-plugin/jonaprieto.edgemark ~/.config/omarchy/plugins/jonaprieto.edgemark
omarchy-shell shell reloadPlugins
omarchy bar put jonaprieto.edgemark --before omarchy.bluetooth
```

## Build from source

Install the build tools too, then build, test and install:

```bash
sudo pacman -S --needed base-devel cmake dbus python git
bin/test && cmake --install build --prefix ~/.local
```

The install step runs only if all tests pass. To build without testing, use `bin/build`.

The running app keeps using the old version until it restarts:

```bash
pkill -x edgemark
```

CMake stores the folder's path in `build/`. If you move this folder, delete `build/` and build again.

## Version

`edgemark --version` prints it. For a new release, change it in `src/main.cpp` and `manifest.json`.

## Installed files

Everything goes under `~/.local`:

- `bin/edgemark`: the app
- `lib/edgemark/edgemark-render`: draws formulas and diagrams, and makes PDFs
- `share/applications/edgemark.desktop`: the launcher entry
- `share/icons/hicolor/scalable/apps/edgemark.svg`: the icon
- `share/edgemark/omarchy-plugin/jonaprieto.edgemark`: the bar icon
- `share/licenses/edgemark/LICENSE`: the license
