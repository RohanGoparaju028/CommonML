---
layout: default
title: Install CommonML
---

# Install CommonML (Windows, macOS, Linux)

CommonML installs as a single native `cml` CLI (compiler, build system, test runner, and package manager).

## Quick One-Line Install

### macOS & Linux

```sh
curl -fsSL https://rohangoparaju028.github.io/CommonML/install.sh | sh
```

### Windows (PowerShell)

```powershell
irm https://rohangoparaju028.github.io/CommonML/install.ps1 | iex
```

Verify installation from any directory:

```sh
cml --version
cml new my_app
cd my_app
cml run
```

## Prebuilt Release Installers

Download platform installers from [GitHub Releases](https://github.com/RohanGoparaju028/CommonML/releases):

| OS | Package Format | What it installs |
| --- | --- | --- |
| **Windows (x64)** | `.zip` + `install.ps1` | `cml.exe`, runtime, stdlib, and editors |
| **macOS** | `.pkg` or `.tar.gz` | `/usr/local/bin/cml`, runtime, stdlib, and editors |
| **Linux** | `.deb` or `.tar.gz` | `/usr/bin/cml`, runtime, stdlib, editors, and XDG MIME (`commonml.xml`) |

### Linux (`.deb`)

```sh
sudo dpkg -i commonml-*-Linux.deb
sudo update-mime-database /usr/share/mime
```

### macOS (`.pkg`)

Open `commonml-*-Darwin.pkg` (or run `sudo installer -pkg commonml-*-Darwin.pkg -target /`).

## Build & Install From Source (No CMake)

```sh
git clone https://github.com/RohanGoparaju028/CommonML.git
cd CommonML
./bootstrap-native
./install.sh
```
