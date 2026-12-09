# Changelog

## 0.4.2 — 8 December 2026

- Keep all panes open and remove their Close buttons. Reopen panes hidden by an older layout.

## 0.4.1 — 8 December 2026

- Keep all dock tab labels readable at startup and when switching panes.

## 0.4.0 — 8 December 2026

- Replace the WinUI application with a native Titania Qt desktop workspace.
- Upgrade in place and import Jupiter preferences and unfinished queue entries.
- Install Libation as an optional, checksum-verified tool. Open its GUI from Audible Library to manage sign-in.

## 0.3.1 — 20 November 2026

- Corrected text on the Audible Library page.

## 0.3.0 — 20 November 2026

- Added gallery-dl for galleries and mixed media posts, with verified installation from Codeberg.
- Added TwitchDownloader for VODs, clips, JSON chat archives, and MP4 chat rendering.
- Added Audible Library to load and refresh a Libation library and queue audiobook backups.
- Saved specialist download types with unfinished queue entries.

## 0.2.0 — 1 November 2026

- Adopt Jupiter.UI 1.1 with a standard title bar, menu bar, left navigation, flat queue and
  separate Downloads, Clipboard, Tools and Settings pages.
- Add shared dark/light/Windows theme settings and Windows/custom accent controls.
- Remember window placement and clamp it to the current display work area.
- Deliver a per-user Windows installer, Start Menu shortcut, app icon and registered uninstaller.
- Move download output interpretation into a tested Rust core through an owned C ABI.
- Accept dropped text/Markdown/CSV/HTML files; keep the Windows drop deferral alive while reading.
- Preserve damaged saved queues in unique recovery copies and report the failure.
- Preserve existing queue/settings locations, download options and verified tool updates.
- Add locked dependencies, a public Jupiter.UI source snapshot and build/release instructions.

The minimum Windows version is now Windows 11 24H2 because of the shared Jupiter.UI library.
