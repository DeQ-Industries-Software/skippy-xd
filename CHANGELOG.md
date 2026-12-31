# Changelog

## 1.1.1 · Animated return on cancel

- Press Esc or left-click an empty area of the overview to return to the window that was active when you opened Skippy-XD. Highlighting another thumbnail does not change the destination.
- Both actions now use the same return animation as pressing the shortcut again. They respect your existing animation settings.

## 1.1.0 · Display selection, refresh rates and shortcuts

- Choose a display for the overview or follow the pointer. If the chosen display is unavailable, the overview follows the pointer.
- Detect the active refresh rate of any connected display without changing where the overview opens or modifying the desktop display settings.
- Preserve two decimal places in the settings panel, saved profile and animation timing. Rates such as 59.82 Hz and 60.00 Hz now remain distinct.
- Add the RandR development library and `xrandr` utility to the Ubuntu and CachyOS installation instructions.

- Capture a keyboard shortcut in XFCE or assign a middle or side mouse button directly in Skippy-XD. Press the same shortcut again to return to the original window.
- Use the new Startup tab to run Skippy-XD in the background at login, independently of the mouse assignment.
- Save pending shortcut changes together with your preferences. Restoring the default visual profile preserves your shortcuts and startup choice.
- The settings panel and application menu now follow your session language, with English and Spanish available.
- The window manager draws the settings window’s title bar and controls. The title includes the public release number.

## 1.0.0 · First public release by DeQ Industries

- Choose from three window layouts with live previews, icons and labels on X11.
- Animate the transition into and out of the overview with XPresent when available. Press the shortcut again to return to the original window.
- Customize the selection border’s color, thickness, spacing and corner radius.
- Keep XFWM4 window frames visible and exclude Plank to prevent a black rectangle at the bottom of the screen.
- Preview changes in the GTK 3 settings panel, back up the previous profile automatically and restore the original settings.
- Build and install for a single user with scripts and instructions for Ubuntu and CachyOS.

This edition is based on Skippy-XD 0.10.7.1. See the [upstream changelog](CHANGELOG) for earlier releases.
