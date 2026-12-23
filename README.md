# cbdesk

A small CrunchBang-style desktop written in C++ and Xlib. It runs full screen
inside your Linux container, on top of the Chrome desktop.

## Install

    unzip cbdesk.zip
    cd cbdesk
    ./install.sh

Then open **cbdesk** from the Chrome launcher, or run `~/.local/bin/cbdesk-start`.
If it does not fill the screen, press the Full screen key on your keyboard.
To try it in a window first: `~/.local/bin/cbdesk-start 1280x720`

## Using it

| Action | How |
|---|---|
| Menu | Right-click (two-finger tap) the desktop, then left-click an entry |
| Move a window | Drag its title bar |
| Resize | Drag the bottom-right corner, or right-drag the title bar |
| Minimise, maximise, close | `_`  `□`  `×` |
| Desktop cube | Ctrl+Tab anywhere, Tab after clicking the bare desktop, or **Cube** on the dock |
| In the cube | Tab / arrows / drag to spin, Enter or click to open, Esc to cancel |
| Move window to another desktop | Menu, then **Send window to next desktop** |
| Wallpaper | Right-click a picture in Files, then **Wallpaper: stretch** or **repeat** |
| Switch / close window | Alt+Tab / Alt+F4 (ChromeOS may keep these for itself) |
| Terminal | Search key + Enter (if ChromeOS passes it through), or the dock |
| Show or hide the monitor | **Stats** on the dock |
| Leave | Menu, then **Exit desktop** |

## Parts

`cbwm` (windows and menu), `cbdock`, `cbclock`, `cbconky` (monitor),
`cbfm` (file manager). Each is a separate program with its source in `src/`.

## Settings, in ~/.config/cbdesk

* `theme.conf`: hex colours, fonts, clock format, terminal and editor
* `menu.xml`: the menu. Categories fill themselves from installed apps
* `autostart`: the startup list

Colour and menu changes apply on your next right-click. Some panels redraw
within a few seconds; "Restart dock, clock and monitor" redraws all of them.
A changed `dock_height` or `clock_width` needs that restart too, and the
window manager picks it up the next time you start cbdesk.

## File manager

Double-click opens. Right-click for copy, cut, paste, rename, delete.
Delete moves to `~/.local/share/Trash/files`. Keys: Backspace (up), F2, F5, Del.
Text entry in its prompts is plain ASCII.

## Good to know

* It does not replace ChromeOS. ChromeOS shortcuts still work.
* The monitor reports what Linux sees: the container's CPU, memory, disk and
  network, not the whole Chromebook.

## Remove

    cd ~/.local/bin && rm cbwm cbdock cbclock cbconky cbfm cbdesk-start
    rm ~/.local/share/applications/cbdesk.desktop

Your settings stay in `~/.config/cbdesk`.
