# OS desktop shell

The default desktop layout follows OS-MASTER's desktop organization, implemented using OS 8's native Explorer and shell theme engine.

- A full-width bottom panel, 70 logical pixels high, contains Start, pinned and running applications, the notification area and clock.
- The two-column Start menu uses the existing native pinned applications, All Programs list, search and power actions. On new profiles, the taskbar and Start menu initialize their pins from the available native applications; existing personal pin collections are not replaced.
- The desktop sidebar groups Places, Launcher and Tools, using native folder and application shortcuts. It is 208 logical pixels wide on the primary display, scrolls when necessary and hides automatically when there is too little space.
- Settings > Personalization > Taskbar controls the sidebar's visibility and side. The sidebar only reserves the desktop icon area: application windows can still use the full available display above the taskbar.
- Other taskbar themes and custom layouts remain available; the sidebar's preferences are independent of them.

The layout is native to OS 8 and does not import OS-MASTER's kernel GUI or change the operating system version.


## OS-MAIN feature flags

Settings > Personalization > Taskbar exposes the individual features of the OS-MAIN (OS-MASTER main) desktop profile. All five are enabled by default. Each is a per-user `REG_DWORD` under `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced`. Missing or unreadable values use the enabled default; zero disables a feature and nonzero enables it.

| Value | Enabled | Disabled |
|---|---|---|
| `OSMainDesktopPanel` | 70-logical-pixel full-width icon panel | Standard Explorer taskbar unless the user customized the panel |
| `OSMainStartMenu` | Native two-column Start menu | Alternative Kickoff launcher when available, otherwise the native menu |
| `OSDesktopSidebar` | Show Places, Launcher and Tools when the display has room | Hide the sidebar and restore the desktop icon area |
| `OSMainTaskbarPins` | Seed available taskbar apps on shell startup for an uninitialized pin collection | Do not seed taskbar pins |
| `OSMainStartPins` | Seed available native Start menu apps when no saved list exists | Do not seed Start menu pins |

The panel and launcher switches apply only to the OS default layout package (`org.libernt.default`) and the OS-MAIN theme layouts, not to unrelated theme layouts. Explicit per-theme panel options are still applied. The pin switches also cover other layouts that already initialize icon taskbar pins. Disabling the panel does not disable default pin initialization. Neither pin switch deletes, rewrites, or hides an existing pin collection. The sidebar retains its existing visibility value and separate left/right preference.

Settings broadcasts changes to the taskbar panel and desktop sidebar. A Start menu change applies on the next opening; taskbar defaults are considered at the next shell startup, and Start defaults when the native menu initializes.

## Systemwide OS-MAIN theme

In Settings > Personalization > Systemwide feature flags, an administrator can enable the OS-MAIN theme for every user and select its dark or light variant. The flags are native-view `REG_DWORD` values in `HKLM\Software\OS\FeatureFlags`:

| Value | Default | Meaning |
|---|---|---|
| `OSMainTheme` | `0` | Set to `1` to override the selected global theme, color scheme, shell style, window decoration and widget style for all profiles. |
| `OSMainThemeLight` | `0` | Set to `1` for the light palette; otherwise use the dark palette. Ignored unless `OSMainTheme` is enabled. |

Restart after modifying either flag. The installed system theme packages take precedence over user-local themes; ordinary users cannot change the machine flags or replace the selected global theme while the override is enabled. Turning off `OSMainTheme` and restarting restores the previous per-user theme selection. Individual desktop feature switches and accessibility settings remain separate.

The native theme engine consumes OS-MASTER's colors and appearance metrics through installed KDE-format theme packages. The port retains the OS 8 widget renderer and shell rather than replacing them with OS-MASTER's kernel GUI. Some decoration effects and geometry are limited by the native renderer.
