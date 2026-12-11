[![Listed on RemadeByAI](https://remadebyai.com/assets/badge/listed-dark.svg)](https://remadebyai.com/apps/fluidwin/)

**English** | [Türkçe](docs/README.tr.md)

# FluidWin

**Windows, redesigned from scratch. By one person, for the love of it.**

FluidWin is my small personal project. One day I wondered what Windows would feel like if it were softer, more
alive and more pleasant to use. So I started redesigning it, one piece at a time.

It is an app that sits on top of Windows 11 and changes how it looks and feels. When you close it, Windows goes back
exactly to how it was.

<p align="center">
  <img src="docs/gif/genio.gif" width="560" alt="A window minimizing into the dock and coming back out">
</p>

## What's new in 1.6.1

Fixes for two screens with different refresh rates and for low-power laptops.

- **Two screens, smoother:** animations, the dock and the search wave now follow the refresh rate of the screen they
  are on, so a 75 Hz monitor next to a 165 Hz laptop no longer stutters. A window minimizing from one screen to the
  dock on the other keeps the pace of the screen it is crossing.
- **Capsules and Island menus on small screens:** on laptops with a high scale the right-click menus fell back to the
  Droplet look. Now they keep the style you picked, and join into one piece only if the expanded menu doesn't fit.
- **Snappier menus:** the mouse no longer lags for up to a second while a glass menu opens.
- **Lighter glass windows:** search, control center and settings no longer wait for the screen on every redraw.
- **Newly installed apps** show up in search and in the app list without restarting FluidWin.

## What's new in 1.6.0

Mostly fixes and polish, plus a games library and new looks for menus and previews.

- **Games library** (PR #25 by @CJKaufman): a Games view that finds your games from Steam, Epic, GOG, Xbox, EA app,
  Ubisoft and Battle.net, with their artwork. Turn on its dock button in Settings > **Games**; it is off by default.
- **Better full-screen game detection** (from PR #34 by @CJKaufman): Unreal, Unity, Source and other engine windows,
  and the games in your library, are recognized, so the dock stays out of the way.
- **The notch steps aside** (#57): when an app window sits under it, the notch shrinks to a thin line, so you can see
  and click the browser tabs below. Rest the mouse on the top edge of the screen to open it.
- **Liquid glass menus and previews:** new styles for the right-click menus (Droplet, Capsules, Island) and for the dock
  window previews (Pedestal, Fan, List), in Settings > General.
- **12-hour clock** (#60).
- **Close background apps** from the control center: Close first, then Force quit if the app doesn't respond.
- **Fixes:** an app that moved to a new folder after an update can be added to the dock again (#61), Latin text is no
  longer reversed in Arabic, dragging a file out of the Downloads stack no longer freezes FluidWin, the clipboard
  history no longer copies an item again when you reuse it, glass windows redraw after a graphics driver reset, and
  many small fixes from a deep code review.
- **Turkish:** two strings polished and the Turkish README updated (PR #52 by @bugycugy).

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

### Custom cursors

Drop a cursor pack (a `.zip`, `.rar` or `.7z`, like the ones you find on DeviantArt) into the **Cursor** section of
the settings: FluidWin figures out which cursor goes where and uses it while it is open. When FluidWin closes, your
Windows cursors come back. It also works on Windows builds where the Windows settings don't apply custom cursors.

### Settings

Every feature can be turned on or off from the settings, divided into simple sections. You also choose the
language (eight of them), the shape of the corners, how the dock glass looks, and one of FluidWin's own wallpapers.

<p align="center">
  <img src="docs/gif/impostazioni.gif" width="560" alt="The settings window">
</p>

...and a lot more.

## What's new in 1.5.1

- **Drag files onto the dock:** hold a dragged file over an app's icon and its window comes to the front; drop it on
  the icon and the app opens it (#55).
- **Minimized windows in Alt+Tab:** the overview now shows them too, as a tile with the app icon; pick one to restore
  it. You can turn this off in Settings > Keyboard and mouse (#53).
- **Clicking a notification** brings the app's open window to the front instead of opening a new one (#54).

## What's new in 1.5.0

A release about going deep: three full code reviews, a whole morning of stress tests, and the bugs they found fixed.
A few small things you asked for came along too.

- **Lighter on video memory:** dragged windows now fade into a clean tile in the window's own color, with the FluidWin
  logo engraved in the middle, and fade back when you let go. The old live preview used a Windows capture feature
  that keeps a window-sized piece of video memory for every drag until the app closes. You can turn it back on in
  Settings > Animations > **Live windows**.
- **Notch size:** small, normal or large, in Settings > Notch & notifications (#48).
- **Keyboard layout in the control center:** with two or more layouts installed, a button shows the active one (ENG,
  ITA...); click to switch, right-click for the list (#42, idea from PR #44 by @CJKaufman).
- **Notifications and calendar** grow out of the dock glass, like the control center.
- **Light and dark theme:** the control center and the launcher follow the dock glass (light text on a dark dock even
  with the light theme), and switching the theme fades smoothly instead of flashing.
- **Switching virtual desktops** with Ctrl+Win+Left/Right fades smoothly.
- Win + mouse (scroll or click) no longer opens the launcher (PR #43), the dock icons stay still while a panel is
  open (PR #47), and Downloads and the Recycle Bin can be hidden from the dock (PR #38, #27), all by @CJKaufman.
- **Fixes:** apps opened from the dock start in their own folder (#39), Rename in the right-click menu renames the
  item you clicked, clicking the dock date closes the panel again, the notch shelf keeps files while you drag them
  out, the right-click menu and the Win shortcuts work right after locking the PC with Win+L, and FluidWin's safety
  process restarts itself if something closes it.
- **Faster and quieter:** pinned apps load in the background, FluidWin wakes up less often when idle, and it keeps
  less video memory at rest.

## What's new in 1.4.0

The dock is now one piece of glass that grows into everything else.

- **New dock glass:** the dock blurs and tints what is behind it, like real glass. Blur, tint, saturation and edge
  light can be adjusted in Settings > Dock.
- **The control center and the launcher grow out of the dock:** press the control center icon or the Windows key and
  the dock glass stretches into the panel, then shrinks back when you close it.
- **Settings inside the control center:** the FluidWin tile opens the settings right in the panel, with larger text
  and controls.
- **Move the dock by dragging it:** hold Alt and drag the dock to the bottom, top, left or right edge of the screen.
- **Dock on the left or right:** the control center and the settings fill the whole height of the dock, with larger
  controls and even spacing.
- **Open windows are shown with small lines** under each icon (one line per window, up to three), always inside the
  glass.
- **Brightness for laptop screens** in the control center, and an **Energy saver** button that switches it directly.
- **Time and date in the dock** fade in and out smoothly when you turn them on or off.
- Settings are tidier: nothing is cut off any more (languages, corners, minimize style, long descriptions), and the
  settings icon is easier to read.
- **Turkish:** FluidWin now speaks eight languages, with a Turkish README too (#30).
- **Pinned apps:** apps you uninstalled no longer stay in the dock, Store apps pinned in Windows can be hidden, and
  Windows Settings shows up with its own name and icon and can be added to the dock (#33, PR #37 by @CJKaufman).
- **Notifications in the hidden notch** are as wide as their text, with a cleaner shape, and apps without an icon show
  their initial instead of an empty square (#40).

## What's new in 1.3.1

A quick fix release.

- **Pinned apps match the Windows taskbar:** apps from the Microsoft Store (WhatsApp, Outlook...) now show up, and
  there are no more blank icons or duplicate icons (for example Discord after an update).
- **Full-screen apps:** the dock now comes back when you move the mouse to the screen edge (games are unchanged).
- **Volume in the hidden notch:** smaller and tidier.

## What's new in 1.3.0

The biggest FluidWin update so far: new features, a lot of what you asked for in the Issues, and the most thorough
review the code has ever had.

- **Seven languages:** Italian, English, Spanish, French, German, Portuguese and Arabic (read from right to left).
- **Dock:** live window previews, app commands (jump lists) in the right-click menu, drag to reorder icons, hide apps,
  show the desktop, and a choice of position (bottom, top, left or right).
- **Launcher and search:** files and folders from the Windows search index.
- **Control center:** choose a Wi-Fi network, non-Gregorian calendars, weather city, news source and °C/°F.
- **Notch:** can stay hidden until it has something to show; click the music to jump to the app that is playing;
  animated edges; microphone and camera dots right after the date.
- **New animations:** a smoother maximize and a new "drop into the dock" minimize.
- **Look:** rounded, slightly rounded or square corners; FluidWin's own wallpapers; a new logo.
- **Quick exit and emergency exit** (Ctrl+Alt+Shift+F12).
- **Option to leave the Win key to Windows** (for those who use another launcher), and support for more cursor packs.
- **A full code review:** every file was read again by an independent reviewer. More than 150 problems were found and
  fixed, most of them rare: crashes, hangs, cases where Windows could be left in the wrong state, and many small
  glitches. Restoring Windows after a crash or a forced close is now safer than ever.

## What's new in 1.2.3

- **Snapping:** FluidWin now snaps windows itself, with animations. Drag a window to an edge or a corner, use
  Win+Left/Right, or pick a layout from the maximize button or with **Win+Z** (see above). Maximized windows can be
  dragged away from the title bar, and the content no longer stretches while a window changes size.
- **Updates:** FluidWin tells you when a new version is out and can download and install it with one click (see
  **Updates** below).
- **Right-click menu:** it follows the mouse smoothly, submenus open reliably, and **Rename** and **Share** work.
- The close animation plays for every window, also for apps that draw their own buttons and for Windows Settings;
  the dock stays up until a minimizing window has gone into it.
- The settings window opens with its animation however you open it.
- Softer, smoother animations for the notch.
- With more than one screen, the dock works on every screen without restarting FluidWin and without bringing back
  the Windows taskbar.

## What's new in 1.2.2

- **Maximize and restore animate the same way for every app**, with the maximize button, a double-click on the title
  bar or Win+Up/Win+Down, and without the flicker at the start (also with Windows Settings, File Explorer, Discord and
  apps that draw their own title bar buttons).
- **Custom cursors:** a new Cursor section in the settings (see above).
- **Battery** in the control center and in the notch notice, for laptops.
- The jelly effect starts reliably even right after another animation; clicks during an animation no longer reach the
  window behind.
- The clock in the dock adapts to the space; Store apps open faster from the dock.
- Fixed a rare crash at the end of an animation.
- Fixed the genie effect for apps whose minimize button is drawn by the app or answers like a title bar (Free
  Download Manager, Discord); "Close" in the dock closes like the Windows taskbar does.

## What's new in 1.2.1

A release focused on fixes and on the feedback received after 1.2.0.

- **Dock:** a dot for each open window (up to three) and the list of windows in the right-click menu; apps with
  untitled windows (and Discord, File Explorer, Teams, updated Store apps) are recognized as already open instead of
  starting again or showing two icons.
- **New Dock section in the settings:** auto-hide on or off, keep maximized windows above the dock, icon size, space
  between icons, opacity and color. The notch can be turned off, and the time and date can be shown in the dock.
- **Settings are easier to find:** right-click an empty spot of the dock (or the launcher or control center icon).
- **Alt+Tab:** the overview follows the Tab order, and the chosen window comes forward as soon as you release Alt.
- **The notch hides during full-screen videos** (and presentations), as it already did with games.
- **Start with Windows** option.
- **Lighter:** less memory and less work at start-up (the app list and its icons load only when you open the
  launcher), and the notifications panel opens at once.
- **Right-click menu:** a new right-click replaces the open menu; faster in folders with many files; scrolls when it
  is too long.
- **Safer restore:** if FluidWin is closed from Task Manager (even with "End process tree"), the Windows taskbar and
  your windows go back to normal. An app that stops responding no longer freezes FluidWin, and many rare cases where a
  window could stay transparent or "always on top" are fixed.
- Many smaller fixes found by an independent code review.

## What's new in 1.2.0

- The notch comes alive: volume, notifications, music, timer, shelf, microphone and camera dots.
- Volume mixer and clipboard history in the control center.
- Keep awake, silent mode for a set time, and a microphone switch.
- Notification badges, Downloads stack and Recycle Bin in the dock.
- A new right-click menu for the desktop and File Explorer.
- **Ctrl+Win+T** keeps any window always on top.
- Uninstall apps directly from the launcher.
- A clearer settings window, with a diagnostics report for bug reports.
- Better support for more than one screen and for screens with different scaling.
- **Alt+Tab** now opens the overview and **Win+Tab** the search (before it was the other way around).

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
- The interface is in **Italian, English, Spanish, French, German, Portuguese, Arabic and Turkish** (you can switch in the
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
