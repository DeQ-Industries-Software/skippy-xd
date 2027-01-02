# Skippy-XD · DeQ Industries · v1.1.6

[**Leer en castellano**](README.es.md) · [Download v1.1.6](https://github.com/DeQ-Industries-Software/skippy-xd/releases/tag/v1.1.6)

See all your windows at a glance on Linux with X11. Open the overview with **a keyboard shortcut of your choice or even a mouse button**. Select a window to switch to it, or return to your original window by pressing **Esc**, clicking the background or using the same shortcut again.

DeQuevedo’s edition adds a smooth return animation, a rounded selection border, window labels and a GTK settings panel. It keeps XFWM4 window frames visible.

**Plank support is built in.** Leave Plank running with your usual settings. Launch Skippy-XD with the included `./iniciar` script and it will automatically exclude the dock from the overview to prevent a black bar at the bottom of the screen. No changes to Plank are needed.

*DeQuevedo proudly presents yet another fine shitware release no one was waiting for!*

[Changelog](CHANGELOG.md) · [Downloads](https://github.com/DeQ-Industries-Software/skippy-xd/releases) · [License](COPYING)

On older machines try **Workspaces → Lightweight cube**. It keeps the rotation but simplifies perspective. If motion is still uneven, try **Slide**. Triple buffering uses the previous double buffering setting and preserves your choice.

**New in 1.1.6.** The mouse listener prepares X11 and fonts in advance. Cosmos reuses unchanged window positions. Skippy prepares icons and rounded labels between refreshes. [Full changelog](CHANGELOG.md).

**Keyboard-only setup.** Launch the overview once with `skippy-xd-deq` or `./iniciar`. This starts the cache even when no mouse button is assigned. With compositing enabled, open a window, minimize it and open the overview again. Restore and minimize any window that was already hidden when the cache started. Enable **Startup** to collect previews from login.

## Switch workspaces with the mouse

Choose **Shortcuts → Mouse → Capture**, press the middle button or a side button, then click **Save**. Use **Startup** to keep it working after login. A quick click opens the overview. Hold the button and move sideways to switch workspaces. Reverse direction without releasing to go back. With two workspaces either direction switches to the other one.

Open **Workspaces** to choose **Cube**, **Lightweight cube**, **Slide** or **Cover**. Double bounce is independent of the animation. Triple buffering lets both cube modes queue up to two frames ahead with X11 Present. The extra surface uses about 8 MiB at 1080p during the gesture. The animation speed slider runs from 50% to 120%. Higher values from previous versions are capped at 120%. Click **Save** and try the next gesture. The default is 100%. The 555 ms base time excludes workspace preparation and the optional bounce.

Choose **Automatic** for a single row or column, or force **Horizontal** or **Vertical**. In a column move up or down. The dots and arrows rotate with the gesture. Choose a centered indicator, a pointer indicator or no indicator. Size ranges from 75% to 200%. Click **Save** and try the next gesture. **Preview** tests the window overview only.

## Before you start

This edition requires **X11** and has been tested with XFCE and XFWM4. Run `echo "$XDG_SESSION_TYPE"` in a terminal. If it prints `wayland`, log in to an X11 session such as XFCE before starting Skippy.

### Minimized windows and labels

The snapshot cache survives a restart of the mouse listener within the same X11 session. Logging out clears it. Enable **Startup** in Settings and save your changes to keep the background process running. With X11 compositing enabled, Skippy can then show the last visible image of a minimized window. A slightly darker preview with a blue minimize symbol and a framed **Minimized** label identifies the minimized window. The image stays frozen until you restore the window. Skippy keeps these previews in memory only, with a 128 MiB budget for retained window images. The oldest images are released first.

If the window was already minimized when Skippy started, restore it once and minimize it again. When no image is available, Skippy shows the window title and an application icon or a small window symbol on a solid background.

If space is still too tight, a label can move inside its own preview to avoid covering another window.

Use an X11 compositor for snapshots and workspace transitions. In XFCE, enable **Window Manager Tweaks → Compositor → Enable display compositing** and configure at least two workspaces under **Settings → Workspaces**.

## CachyOS · x86_64

Download `skippy-xd-deq-1.1.6-1-x86_64.pkg.tar.zst` and `SHA256SUMS.release` from [v1.1.6](https://github.com/DeQ-Industries-Software/skippy-xd/releases/tag/v1.1.6). Open a terminal in that folder. Run each line separately and stop if verification fails.

```bash
grep '  skippy-xd-deq-1.1.6-1-x86_64.pkg.tar.zst$' SHA256SUMS.release | sha256sum -c -
sudo pacman -U ./skippy-xd-deq-1.1.6-1-x86_64.pkg.tar.zst
skippy-xd-deq-settings
```

Log out and back in after upgrading. To **build a local package**, download `PKGBUILD` and `SHA256SUMS.release` into an empty folder. Review the build recipe and run these commands. Only the first command uses sudo.

```bash
sudo pacman -S --needed base-devel
grep '  PKGBUILD$' SHA256SUMS.release | sha256sum -c - && makepkg -si
```

## Ubuntu 24.04 or Xubuntu 24.04 on amd64 · Install without compiling

Download `skippy-xd-deq_1.1.6_amd64.deb` and `SHA256SUMS.release` from [Releases](https://github.com/DeQ-Industries-Software/skippy-xd/releases/tag/v1.1.6). Open a terminal in the download folder. Run each line separately and stop if a check fails.

```bash
dpkg --print-architecture
grep '  skippy-xd-deq_1.1.6_amd64.deb$' SHA256SUMS.release | sha256sum -c -
sudo apt install ./skippy-xd-deq_1.1.6_amd64.deb
skippy-xd-deq-settings
```

The first command must print `amd64`. The launcher is `skippy-xd-deq`. After a package upgrade, log out and back in to restart the listener. For other architectures or a local build, follow the steps below. Choose one installation method per account.

## 1. Build from GitHub · Install dependencies

Open Terminal and copy the block for your distribution. The password prompt may show nothing while you type. Stop on errors before moving to step 2.

### Ubuntu 24.04 or Xubuntu 24.04

```bash
sudo apt-get update
sudo apt-get install -y git build-essential meson ninja-build pkg-config util-linux libx11-dev libx11-xcb-dev libxcb1-dev libxcursor-dev libxcomposite-dev libxdamage-dev libxext-dev libxfixes-dev libxft-dev libxinerama-dev libxrender-dev libxpresent-dev libxrandr-dev x11-xserver-utils libjpeg-dev libpng-dev libgif-dev zlib1g-dev python3-gi gir1.2-gtk-3.0 xfconf
```

### CachyOS or Arch Linux

```bash
sudo pacman -S --needed git base-devel meson ninja pkgconf util-linux libx11 libxcb libxcursor libxcomposite libxdamage libxext libxfixes libxft libxinerama libxrender libxpresent libxrandr xorg-xrandr libjpeg-turbo libpng giflib zlib python-gobject gtk3 xfconf
```

## 2. Build v1.1.6 on a new machine

Open a terminal in your desktop session and run these commands as a regular user. Choose a fresh installation directory.

Run one line at a time. Stop if a command fails. The checksum step verifies this release before compilation. To test the overview without adding a menu entry, skip `./instalar-menu`.

```bash
mkdir -p ~/.local/opt
git clone --branch v1.1.6 --depth 1 https://github.com/DeQ-Industries-Software/skippy-xd.git ~/.local/opt/skippy-v1.1.6
cd ~/.local/opt/skippy-v1.1.6
sha256sum --quiet -c SHA256SUMS
./compilar
test -x build/skippy-xd && python3 tests/translations.py
./instalar-menu
./iniciar
```

A successful checksum check is silent. If the folder already exists, use a fresh path in both commands. Open two windows before testing. Press **Esc** to close the overview. Open **Skippy-XD Settings** from the application menu or run `./ajustes`.

### Rebuild offline

Keep the [release archive and its SHA-256 checksum](https://github.com/DeQ-Industries-Software/skippy-xd/releases/tag/v1.1.6) alongside your personal settings backup. Once the dependencies are installed, you can rebuild offline. To use the archive instead of cloning the repository, run these commands from the directory containing both files.

```bash
sha256sum -c skippy-deq-v1.1.6.tar.gz.sha256
mkdir -p ~/.local/opt
tar -xzf skippy-deq-v1.1.6.tar.gz -C ~/.local/opt
cd ~/.local/opt/skippy-deq-v1.1.6
./compilar
test -x build/skippy-xd && python3 tests/translations.py
./instalar-menu
./iniciar
```

The build creates `build/skippy-xd`. Always launch it through `./iniciar` to load your profile and enable the shortcut toggle. Nothing needs to be installed in `/usr`. If you change CPUs or distributions, rebuild from a fresh copy of the source. Leave the old `build` directory behind.

### Building for older processors

For local use, follow steps 1 and 2 on the target computer. For distribution, use a baseline x86-64 Arch build environment with generic glibc startup objects. On CachyOS, changing `-march` alone can leave a v3 requirement in the executable. After compiling, use the following check. If the required ISA includes v2, v3 or v4, the binary will not run on a Core 2 Duo. Check the libraries and test on the target computer as well.

```bash
LC_ALL=C readelf -n build/skippy-xd | grep "ISA needed"
```

## 3. Shortcuts and startup

Open **Skippy-XD Settings → Shortcuts**. Choose **Capture** next to Keyboard or Mouse, press the shortcut, then click **Save**. Press Esc to cancel capture. Use **Remove** and **Save** to clear an assignment.

- **Keyboard** uses XFCE’s `xfconf-query`. Choose an available function key or a key combination with Ctrl, Alt or Super.
- **Mouse** supports the middle button and side buttons, optionally with modifiers. This replaces the button’s usual action. Pause any other remapper that uses it first.
- **Startup** lets you start Skippy-XD in the background at login without opening the overview. Enable this and click **Save** to keep your mouse shortcut available across sessions. The keyboard launcher also works without a resident process.

### Updating an existing installation

To upgrade a source build, use the new release archive and its matching checksum or clone the new tag as shown above. No profile migration is required.

Before switching paths, note your shortcuts. Remove the mouse and keyboard assignments and turn off startup in the old settings, then save. Log out and back in. Build in a fresh directory and run `./instalar-menu` there. Your personal profile stays in place. If your keyboard shortcut points to an older installation, update its path in XFCE before deleting that directory. The application stores the startup command and mouse binding in `~/.config/autostart/skippy-deq.desktop` and respects `XDG_CONFIG_HOME`. Reassign the shortcuts and enable startup in the new settings. Keep the new directory in place.

### Manual keyboard setup in XFCE

If you prefer to set up the shortcut in XFCE, run `realpath iniciar` from the project directory. In **Settings → Keyboard → Application Shortcuts**, add the resulting path as a command and press your preferred key combination.

### Using the overview

| Action | Result |
| --- | --- |
| Your keyboard shortcut or mouse button | Open the overview |
| Same shortcut or button again | Return to the original window, even if another thumbnail is highlighted |
| Left-click a thumbnail, press Enter or press Space | Switch to the selected window |
| Esc or left-click an empty area | Return to the original window with the same animation as the shortcut |
| Middle click | Ask the application to close the window |
| Right click | Minimize the window |

## 4. Settings and backups

Open **Skippy-XD Settings** from the XFCE menu or run `./ajustes`. XFWM4 draws the title bar and window controls using your desktop theme. The settings panel follows your session language. Spanish sessions use Spanish, and other sessions use English.

| Button | What it does |
| --- | --- |
| Preview | Try the window overview without saving. Press Esc to exit. |
| Save | Save your profile, shortcuts and startup choice. |
| Restore defaults | Ask for confirmation, then restore the entire original profile, without changing shortcuts or startup. |

Your profile lives in `~/.config/skippy-deq/skippy-xd/skippy-xd.rc`. If you set `XDG_CONFIG_HOME`, it replaces `~/.config`. Each time you overwrite your profile, the previous copy is saved as `skippy-xd.rc.bak`. Copy your personal profile when moving to another machine. Leave the reference profile in `rapido-config` untouched.

To restore defaults without opening GTK, run `./ajustes --restaurar` from the installation directory.

### Animation and selection settings

If the `[deq]` section is missing, Skippy uses the original defaults. With `returnMs = 0`, the return animation takes 7/6 of the opening duration plus a synchronization delay. The switches `reverseEnabled`, `fadeEnabled` and `ringEnabled` accept `1` or `0`. Set `ringWidth`, `ringGap` and `ringRadius` in pixels and `ringColor` as a hexadecimal RGB value.

### Overview display and refresh rate

Choose where the overview opens and how Skippy times its animations separately.

| Setting | What it controls |
| --- | --- |
| **Layout → Overview display** | Select a connected display by name or choose **Follow pointer**. If the selected display is disconnected, Skippy uses the display under the pointer. |
| **Motion → Detect Hz…** | Read active modes with `xrandr --current`. Pick a display and click **Use refresh rate** to copy its rate into the reference field. You can also enter a value manually. |

For example, you can keep the overview on HDMI-1 while changing the reference rate from 60.00 to 59.82 Hz. Click **Preview** to try the change, then **Save** to keep it. Detection reads the current refresh rate once. It leaves your desktop resolution, refresh rate and primary display unchanged.

The reference rate accepts 1–200 Hz with two decimal places. The configuration file uses a decimal point, for example `animationRefresh = 59.82` under `[appearance]`. Existing integer values still work. The default profile uses 60 Hz, a 286 ms opening animation and visible window frames. The destination is stored as `targetOutput` under `[multimonitor]`, with `auto` for **Follow pointer**.

Skippy uses XPresent when available. Run `SKIPPY_TIMING=1 ./iniciar 2>timing.log` to record presentation timing. MSC values count X server refresh cycles. They cannot tell you exactly what appeared on the physical display.

## Troubleshooting

- **No overview**. Run `echo "$XDG_SESSION_TYPE"` and check for `x11`. From the source folder run `./iniciar` in Terminal to see errors.
- **No workspace motion**. Check compositing, the number of workspaces, the assigned button and the **Workspaces** switch. Save changes. A keyboard shortcut opens the overview only.
- **Missing dependency**. Rerun the dependency block for your distribution and run `./compilar` again.
- **Wrong settings panel**. Launch `./ajustes` from the directory you just built or `skippy-xd-deq-settings` for the package. Check for v1.1.6 in its title.

## Layout benchmark

Run `./bench/run` from the project directory on Linux with GCC and the build dependencies installed. It compares the reference algorithm in `bench/base.c` with `src/layout.c` across 90 synthetic layouts. It reports median execution time in microseconds and differences in coordinates and overall dimensions. The benchmark excludes startup time and compositor frame delivery. On slower machines, increase the timeout in `bench/run` if needed.

## Credits and license

Based on [felixfung/skippy-xd at 455b3eb](https://github.com/felixfung/skippy-xd/commit/455b3ebcdfd67a2fa1d0315a68c547e3bfa3b2bd). The DeQ Industries release number is v1.1.6. The file `version.txt` retains the upstream version. This edition preserves the original copyright notices and [GNU GPL license](COPYING).

Changes cover rendering, timing, focus management, thumbnails, labels, selection, filtering and startup. The source archive builds with Meson and contains no binaries or third-party packaging recipes.
