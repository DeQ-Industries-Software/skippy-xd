# Skippy-XD · DeQ Industries · v1.1.0

See all your windows at a glance on Linux with X11. Assign **Super+W** in Settings, then press it to open the overview, select a window to switch to it, or press **Super+W** again to return to where you started.

DeQuevedo’s edition adds a smooth return animation, a rounded selection border, window labels and a GTK settings panel. It keeps XFWM4 window frames visible and excludes the Plank dock from the overview.

*DeQuevedo proudly presents yet another fine shitware release no one was waiting for!*

[Changelog](CHANGELOG.md) · [Downloads](https://github.com/DeQ-Industries-Software/skippy-xd/releases) · [License](COPYING)

## Before you start

This edition requires **X11** and has been tested with XFCE and XFWM4. Run `echo "$XDG_SESSION_TYPE"` in a terminal. If it prints `wayland`, log in to an X11 session such as XFCE before starting Skippy.

## 1. Install dependencies

### Ubuntu 24.04 or Xubuntu 24.04

```bash
sudo apt-get update
sudo apt-get install -y git build-essential meson ninja-build pkg-config util-linux libx11-dev libxcomposite-dev libxdamage-dev libxext-dev libxfixes-dev libxft-dev libxinerama-dev libxrender-dev libxpresent-dev libjpeg-dev libpng-dev libgif-dev zlib1g-dev python3-gi gir1.2-gtk-3.0
```

### CachyOS or Arch Linux

```bash
sudo pacman -S --needed git base-devel meson ninja pkgconf util-linux libx11 libxcomposite libxdamage libxext libxfixes libxft libxinerama libxrender libxpresent libjpeg-turbo libpng giflib zlib python-gobject gtk3
```

## 2. Build v1.1.0 on a new machine

Open a terminal in your desktop session and run these commands as a regular user. Choose a fresh installation directory.

```bash
mkdir -p ~/.local/opt
git clone --branch v1.1.0 --depth 1 https://github.com/DeQ-Industries-Software/skippy-xd.git ~/.local/opt/skippy-v1.1.0
cd ~/.local/opt/skippy-v1.1.0
sha256sum -c SHA256SUMS
./compilar
./instalar-menu
./iniciar
```

Press **Esc** to close the overview. Open **Ajustes de Skippy-XD** (Skippy-XD Settings) from the application menu or run `./ajustes`.

### Rebuild offline

Keep the [release archive and its SHA-256 checksum](https://github.com/DeQ-Industries-Software/skippy-xd/releases/tag/v1.1.0) alongside your personal settings backup. Once the dependencies are installed, you can rebuild offline. To use the archive instead of cloning the repository, run these commands from the directory containing both files.

```bash
sha256sum -c skippy-deq-v1.1.0.tar.gz.sha256
mkdir -p ~/.local/opt
tar -xzf skippy-deq-v1.1.0.tar.gz -C ~/.local/opt
cd ~/.local/opt/skippy-deq-v1.1.0
./compilar
./instalar-menu
./iniciar
```

The build creates `build/skippy-xd`. Always launch it through `./iniciar` to load your profile and enable the shortcut toggle. Nothing needs to be installed in `/usr`. If you change CPUs or distributions, rebuild from a fresh copy of the source. Leave the old `build` directory behind.

## 3. Shortcuts and startup

Open **Skippy-XD Settings → Shortcuts**. Choose **Capture** next to Keyboard or Mouse, press the shortcut, then click **Save**. Press Esc to cancel capture. Use **Remove** and **Save** to clear an assignment.

- **Keyboard** uses XFCE’s `xfconf-query`. Try Super+W, a function key or a combination with Ctrl, Alt or Super.
- **Mouse** supports the middle button and side buttons, optionally with modifiers. This replaces the button’s usual action. Pause any other remapper that uses it first.
- **Startup** lets you start Skippy-XD in the background at login without opening the overview. Enable this and click **Save** to keep your mouse shortcut available across sessions. The keyboard launcher also works without a resident process.

### Upgrading from 1.0.0

Build in a fresh directory and run `./instalar-menu` there. Your personal profile stays in place. If Super+W points to an older installation, update its path in XFCE before deleting that directory. The application stores the startup command and mouse binding in `~/.config/autostart/skippy-deq.desktop` and respects `XDG_CONFIG_HOME`. Reconfigure these settings if you move the installation.

### Manual keyboard setup in XFCE

Open **Settings → Keyboard → Application Shortcuts**. Assign **Super+W** to the absolute path printed by `realpath iniciar` from the project directory.

You can also use the terminal. The first command shows the current binding. Save its output before running the second command if you want to restore it later.

```bash
xfconf-query -c xfce4-keyboard-shortcuts -p '/commands/custom/<Super>w'
xfconf-query -c xfce4-keyboard-shortcuts -p '/commands/custom/<Super>w' -n -t string -s "$(realpath iniciar)"
```

| Action | Result |
| --- | --- |
| Super+W | Open the overview |
| Super+W again | Return to the original window, even if another thumbnail is highlighted |
| Left click, Enter or Space | Switch to the selected window |
| Esc | Cancel without animation |
| Middle click | Ask the application to close the window |
| Right click | Minimize the window |

## 4. Settings and backups

Open **Ajustes de Skippy-XD** from the XFCE menu or run `./ajustes`. The settings panel follows your session language. Spanish sessions use Spanish, and other sessions use English.

| Button | What it does |
| --- | --- |
| Probar (Preview) | Try your changes without saving. Press Esc to exit. |
| Guardar (Save) | Save your profile, shortcuts and startup choice. |
| Restaurar valores originales (Restore defaults) | Ask for confirmation, then restore the entire original profile, without changing shortcuts or startup. |

Your profile lives in `~/.config/skippy-deq/skippy-xd/skippy-xd.rc`. If you set `XDG_CONFIG_HOME`, it replaces `~/.config`. Each time you overwrite your profile, the previous copy is saved as `skippy-xd.rc.bak`. Copy your personal profile when moving to another machine. Leave the reference profile in `rapido-config` untouched.

To restore defaults without opening GTK, run `./ajustes --restaurar` from the installation directory.

### Animation and selection settings

If the `[deq]` section is missing, Skippy uses the original defaults. With `returnMs = 0`, the return animation takes 7/6 of the opening duration plus a synchronization delay. The switches `reverseEnabled`, `fadeEnabled` and `ringEnabled` accept `1` or `0`. Set `ringWidth`, `ringGap` and `ringRadius` in pixels and `ringColor` as a hexadecimal RGB value.

The default profile targets 60 Hz with `animationDuration = 286`, `animationRefresh = 60` and `includeFrame = true`. If you change monitors, run `xrandr --current` and set `animationRefresh` to the primary monitor’s refresh rate rounded to the nearest whole hertz.

Skippy uses XPresent when available. Run `SKIPPY_TIMING=1 ./iniciar 2>timing.log` to record presentation timing. MSC values count X server refresh cycles. They cannot tell you exactly what appeared on the physical display.

## Layout benchmark

Run `./bench/run` from the project directory on Linux with GCC and the build dependencies installed. It compares the reference algorithm in `bench/base.c` with `src/layout.c` across 90 synthetic layouts. It reports median execution time in microseconds and differences in coordinates and overall dimensions. The benchmark excludes startup time and compositor frame delivery. On slower machines, increase the timeout in `bench/run` if needed.

## Credits and license

Based on [felixfung/skippy-xd at 455b3eb](https://github.com/felixfung/skippy-xd/commit/455b3ebcdfd67a2fa1d0315a68c547e3bfa3b2bd). The DeQ Industries release number is v1.1.0. The file `version.txt` retains the upstream version. This edition preserves the original copyright notices and [GNU GPL license](COPYING).

Changes cover rendering, timing, focus management, thumbnails, labels, selection, filtering and startup. The source archive builds with Meson and contains no binaries or third-party packaging recipes.
