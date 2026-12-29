# Omarchy EdgeMark

[![Version](https://badgen.net/github/tag/jonaprieto/omarchy-edgemark?label=version)](https://github.com/jonaprieto/omarchy-edgemark/releases/latest)
[![Omarchy plugin](https://badgen.net/badge/Omarchy/plugin/orange)](https://omarchy.org)
[![Built with C++ and QML](https://badgen.net/badge/built%20with/C%2B%2B%20and%20QML/green)](https://doc.qt.io/qt-6/qtqml-index.html)
[![License GPL v3](https://badgen.net/badge/license/GPL-3.0/blue)](LICENSE)
[![Build and test](https://github.com/jonaprieto/omarchy-edgemark/actions/workflows/test.yml/badge.svg)](https://github.com/jonaprieto/omarchy-edgemark/actions/workflows/test.yml)

Write Markdown notes in a panel that slides in from the screen edge. Click the [Omarchy](https://omarchy.org) bar icon to show or hide it.

## Install

EdgeMark has two parts. The desktop app stores and edits your notes. The bar plugin runs `edgemark toggle`. If you already have the app, [skip to the plugin](#2-add-the-bar-plugin).

### 1. Install the app

On x86_64 Omarchy, run these commands to install the dependencies and unpack [EdgeMark v0.1.2](https://github.com/jonaprieto/omarchy-edgemark/releases/tag/v0.1.2) into your home directory.

```bash
sudo pacman -S --needed hunspell layer-shell-qt libsodium qt6-base qt6-declarative qt6-svg qt6-webengine
mkdir -p ~/.local
curl -fL https://github.com/jonaprieto/omarchy-edgemark/releases/download/v0.1.2/edgemark-0.1.2-arch-x86_64.tar.gz -o edgemark-0.1.2-arch-x86_64.tar.gz &&
  tar -xzf edgemark-0.1.2-arch-x86_64.tar.gz -C ~/.local
edgemark --version
```

If the last command fails with “command not found”, add `~/.local/bin` to your session’s `PATH` and sign in again.

### 2. Add the bar plugin

```bash
omarchy plugin add https://github.com/jonaprieto/omarchy-edgemark.git --enable
```

Click the notebook icon on the right side of the bar. Click again to hide the panel. You can also open **EdgeMark** from the launcher.

If you linked the bundled plugin using the previous instructions, your icon already works. Skip this step to avoid a duplicate plugin ID.

## GitHub sync

To use optional GitHub sync, install the GitHub CLI and sign in.

```bash
sudo pacman -S --needed github-cli
gh auth login
```

## Update

For a Git-managed bar plugin, run `omarchy plugin update jonaprieto.edgemark`. To update the desktop app, close EdgeMark, install the [latest release](https://github.com/jonaprieto/omarchy-edgemark/releases/latest) into `~/.local`, then reopen it.

## Build from source

Install the runtime dependencies from step 1, then run these commands from the repository root.

```bash
sudo pacman -S --needed base-devel cmake dbus python git
bin/test && cmake --install build --prefix ~/.local
```

`bin/test` builds the app and runs the tests. Use `bin/build` to build alone. If you move the checkout, regenerate the CMake build directory before rebuilding.

The installation includes the app in `~/.local/bin`, the renderer for formulas, diagrams and PDFs in `~/.local/lib/edgemark`, and the launcher, icon, bundled plugin and license in `~/.local/share`.

For a new release, update the version in `src/main.cpp` and `manifest.json` and refresh the download instructions above.

Based on [EdgeMark for macOS](https://github.com/Ender-Wang/EdgeMark).
