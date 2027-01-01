[![Listed on RemadeByAI](https://remadebyai.com/assets/badge/listed-dark.svg)](https://remadebyai.com/apps/fluidwin/)

<details>
<summary>Choose language</summary>

**English** · [Italiano](docs/README.it.md) · [Español](docs/README.es.md) · [Français](docs/README.fr.md) · [Deutsch](docs/README.de.md) · [Português (Brasil)](docs/README.pt-BR.md) · [العربية](docs/README.ar.md) · [Türkçe](docs/README.tr.md)

</details>

# FluidWin

## FluidWin 2.0.0: the official launch

**1.6.x is the last 1.x release series. Fixes and maintenance updates will still come out, but there won’t be a 1.7, 1.8, or 1.9.** Instead of shipping a new minor version every week, I’m bringing the features, broader support, and performance improvements planned for those releases together in **FluidWin 2.0.0**, which I’m aiming to release in the next few weeks.

**This is the most important release in FluidWin’s history.** It’s the official launch of the product I’ve been building toward: a complete Windows desktop experience, designed as a whole. My goal for 2.0 is to bring FluidWin to a much wider audience and make it a real contender alongside the bigger names in Windows desktop customization. That’s the bar I’ve set for myself.

Thank you to everyone who’s tried FluidWin, reported a bug, contributed, or told someone else about it. You’ve helped take it further than I ever could on my own.

**Let’s reach for the stars. ✨**

---

**Windows 11, made more fluid.**

FluidWin is a free, open-source desktop layer that reimagines how you launch apps, manage windows, and interact with Windows 11. Quit it and your original taskbar comes back.

**[↓ Download for Windows 11](../../releases/latest)**

Portable · No admin rights · No changes to Windows system files

[How to try it](#how-to-try-it) · [How to quit](#how-to-close-it) · [What's new in 1.6.4](#whats-new-in-164)

<p align="center">
  <img src="docs/gif/genio.gif" width="560" alt="A window minimizing into the dock and coming back out">
</p>

**By one person, for the love of it.** I wanted Windows to feel softer, more alive, and more pleasant to use, so I started redesigning it one piece at a time.

## What it does

### The dock

The dock takes the place of the taskbar. It shows your apps, with a small number on the icon when an app has new
notifications. At the end you find a **Downloads** stack (click it to see your latest files) and the **Recycle Bin**,
where you can drag files to delete them.

Rest the mouse on an app to see **live previews** of its windows, rising from behind the icon. Right-click an app for
its **commands** (new window, recent files and so on, the same ones Windows shows), drag icons to **reorder** them,
and hide the apps you don't want to see. The dock can sit at the **bottom, top, left or right** of the screen (hold
**Alt** and drag it to another edge), and it has buttons to show the desktop and bring your windows back.

If you use more than one screen, bring the mouse to the edge of the other screen and the dock moves there.

### The notch

At the top of the screen there is a small notch that shows the time. When something happens, it grows and shows it:
the volume when you change it, notifications as they arrive, the song that is playing with its controls, and a timer.

<table>
  <tr>
    <td><img src="docs/gif/notch-volume.gif" width="400" alt="Volume in the notch"></td>
    <td><img src="docs/gif/notch-notifica.gif" width="400" alt="A notification in the notch"></td>
  </tr>
  <tr>
    <td><img src="docs/gif/notch-musica.gif" width="400" alt="Music in the notch"></td>
    <td><img src="docs/gif/notch-timer.gif" width="400" alt="A timer in the notch"></td>
  </tr>
</table>

It also has a **shelf**: drag files onto the notch to park them there, then drag them out wherever you need them.
A small dot lights up when an app is using the microphone or the camera, and a short notice appears when you connect
headphones or the battery is running low. Click the song that is playing to jump to the app playing it. If you prefer a
clean screen, the notch can stay hidden until it has something to show.

### The control center

The last icon of the dock opens the control center. Everything opens inside the same glass panel: Wi-Fi, Bluetooth,
dark theme, keep awake, silent mode (also for a set time), timer, microphone, notifications, calendar, weather and
news (you choose the city, the news source and °C or °F). You can pick a **Wi-Fi network** right there, and the
calendar follows your Windows calendar, also when it is not the Gregorian one. On laptops it also shows the battery,
with the time left.

<p align="center">
  <img src="docs/gif/centro.gif" width="320" alt="The control center opening from the dock">
  &nbsp;&nbsp;
  <img src="docs/gif/mixer.gif" width="320" alt="The volume mixer in the control center">
</p>

From here you also open the **volume mixer**, with the volume of every audio output and, under it, a separate volume
for every app that is playing. Next to it there is the **clipboard history**, with the last things you copied.

### Windows that move

Windows **minimize into the dock** with a genie effect and come back out of it. They **open and close** with a
little bounce, and while you drag them they turn a bit "jelly-like", with their content still alive.

<p align="center">
  <img src="docs/gif/gelatina.gif" width="640" alt="A window wobbling while it is dragged">
</p>

### The right-click menu

On the desktop and in File Explorer, the right-click menu puts everything in one place: no more "Show more options".
It has the same entries as the Windows menu, with small icons, a quick **Run as administrator**, and an arrow at the
bottom that shows the rest of the entries when you move the mouse over it.

<p align="center">
  <img src="docs/gif/menu-destro.gif" width="560" alt="The right-click menu in File Explorer">
</p>

### Search and overview

**Win+Tab** opens the search: apps, files and folders (from the Windows search index), settings and quick math, while a wave of color lights up the edges of
the screen. **Alt+Tab** opens an overview of all your open windows, and you use it just like the Windows one: hold
Alt, press Tab to move, let go to switch.

<p align="center">
  <img src="docs/gif/ricerca.gif" width="640" alt="The search with the colored edges">
</p>

### Snapping

Drag a window to the top edge of the screen to maximize it, to the left or right edge to fill half of the screen, or
to a corner to fill a quarter. A glass preview shows where it will go, and the window glides into place. **Win+Left**
and **Win+Right** do the same from the keyboard. Rest the mouse on the maximize button (or press **Win+Z**) to pick a
layout: two halves, two thirds and one third, three columns or four quarters. Drag a maximized window by its title bar
to pull it away, or double-click the title bar to restore it. FluidWin's snapping replaces the Windows one only while
FluidWin is open (you can switch back in the settings, **Animations**). Apps started as administrator can't be snapped by
FluidWin.

While you drag, rest at the top edge for a moment to choose from the same layouts. After you snap a window, the free
space shows your other windows: click one to fill it, or press **Esc** to leave it empty.

### Custom cursors

Drop a cursor pack (a `.zip`, `.rar` or `.7z`, like the ones you find on DeviantArt) into the **Cursor** section of
the settings: FluidWin figures out which cursor goes where and uses it while it is open. When FluidWin closes, your
Windows cursors come back. It also works on Windows builds where the Windows settings don't apply custom cursors.

### Settings

Every feature can be turned on or off from the settings, divided into simple sections. You also choose the
language (nine of them), the shape of the corners, how the dock glass looks, and one of FluidWin's own wallpapers.

<p align="center">
  <img src="docs/gif/impostazioni.gif" width="560" alt="The settings window">
</p>

...and a lot more.

## What's new in 1.6.4

Fixes for the problems reported in 1.6.3, and a few new touches.

- **Apps that seemed not to start** now open: some loading screens stayed invisible, for example with Photoshop and
  The Forest.
- **Keyboard language in the notch:** change it with **Alt+Shift** or **Win+Space** and the notch shows the new one
  (#92).
- **Administrator requests** that Windows leaves minimized on the taskbar now show a notice, so you no longer miss
  them.
- **Overview and virtual desktops:** the overview updates when you switch desktop while it is open (#83).
- **Fixes:** scrolling sideways in the settings no longer crashes FluidWin (#89), slow right-click menus and app
  launches no longer freeze it, and the Windows taskbar no longer flashes on a second screen when you minimize a
  window.

> If animations look capped at 60 fps on an NVIDIA card, check **Max Frame Rate** in the NVIDIA Control Panel, under
> **Manage 3D settings**.

## Keyboard shortcuts

| Keys         | What it does                                  |
|--------------|-----------------------------------------------|
| Alt+Tab      | Overview of your open windows                 |
| Win+Tab      | Search                                        |
| Ctrl+Win+T   | Keep the active window always on top (or not) |
| Win+Left/Right | Snap the active window to half of the screen |
| Win+Z        | Choose a layout for the active window         |
| Ctrl+Alt+Shift+F12 | Emergency exit: quit FluidWin and put Windows back as it was, even if FluidWin is not responding |

## How to try it

1. Go to the **[latest release](../../releases/latest)** and download the `FluidWin-x.y.z.zip` file (under
   **Assets**).
2. Extract it anywhere and open `FluidWin.exe`.

That's it. There is nothing to install and nothing else to download.

> Windows may say "Windows protected your PC": this happens with new apps that have no digital signature. Click
> **More info**, then **Run anyway**.

You need **Windows 11**.

## How to close it

Any of these quits FluidWin:

- right-click an empty spot of the dock, then **Quit FluidWin**;
- **Settings**, **General**, **Quit FluidWin**;
- the **control center** (the last icon on the right of the dock), then **In background**, **FluidWin**, **Exit**;
- **Ctrl+Alt+Shift+F12**, the emergency exit. It is handled by a small separate FluidWin process, so it works even if
  FluidWin hangs: if FluidWin does not respond, it is closed by force and Windows is put back anyway.

When FluidWin quits (or crashes, or is closed from Task Manager), Windows goes back to how it was: the taskbar
reappears, windows are visible and opaque again, Windows' own animations, Snap, cursors and "always on top" are
restored, and the space reserved for the dock is released. FluidWin never changes Windows system files.

One exception: if you turned on **FluidWin notifications**, the Windows notification banners stay off until you turn
that option off, because Windows only reads that setting when you sign in.

From the settings you can also turn each feature on or off. To remove FluidWin completely, quit it and delete its
folder.

## Updates

When a new version is published here, FluidWin tells you the next time it starts, with a small card in the top-right
corner. Click **Download**: it downloads the new version from this page, checks that the file is exactly the published
one, replaces itself and restarts. Nothing happens unless you click. You can turn the check off in the settings,
**General**, **Check for updates**.

## How FluidWin is made

FluidWin is an AI-assisted project, built with Claude Code.

I don't write every line of code myself. My role is to define the vision, design the experience, make architectural
decisions, set development constraints, review the implementation, test the results and guide every iteration until
the software behaves as intended.

AI is the implementation tool, not the project owner.

One of my main design principles is to keep FluidWin as non-invasive as possible: it works on top of Windows rather
than attempting to replace or deeply modify the operating system.

I believe AI-assisted development can produce meaningful software when paired with clear direction, careful
supervision, testing and personal responsibility.

The source code is public, so anyone can inspect how FluidWin works and judge the result for themselves.

## Good to know

- This is still an **early version**. I tested it carefully on my PC, but not on every PC in the world. If something
  doesn't work, tell me in the [Issues](../../issues). In the settings, **General**, **Diagnostics**, **Copy** gives
  you a short report (with no personal data) to paste there.
- The interface is in **Italian, English, Spanish, French, German, Portuguese, Arabic, Turkish and Polish** (you can switch in the
  settings). Translations other than Italian and English are new: if something reads oddly, tell me.
- It doesn't ask for administrator rights, doesn't touch Windows files and doesn't inject code into other apps.
- It only goes online for the weather and the city search ([Open-Meteo](https://open-meteo.com)), the news (the public
  feeds of ANSA, BBC News, The Guardian or Al Jazeera) and, at startup, to ask GitHub if there is a new version (no
  personal data is sent).

## For those who want to look at the code

It's all here, in C++. To build it you need [MSYS2](https://www.msys2.org) with `mingw-w64-ucrt-x86_64-gcc`, then
run `compila.ps1`.

## Translations

Thanks to the people who translated FluidWin: Turkish by @bugycugy, Arabic by @ahmdmusa.

## License

[MIT](LICENSE): you can use it, change it and share it freely. (c) 2026 Clooudy.

FluidWin is an independent project, not affiliated with Microsoft.
