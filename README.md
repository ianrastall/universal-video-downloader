# Universal Video Downloader

A native Windows downloader for video, audio, galleries, Twitch chat, and Audible audiobooks.
Paste links, import text files, or drop links and files into Jobs. The Clipboard pane collects
copied links in the background and can scan Windows clipboard history.

- Choose Video or Audio for yt-dlp. Settings controls formats, preferred resolution, subtitles,
  metadata, browser cookies, rate limits and download concurrency.
- Install gallery-dl or TwitchDownloader in Tools to queue galleries, Twitch VODs and clips,
  chat archives, or chat renders. Chat render jobs save both the archive and an MP4.
- Select **Libation** in Tools and install it. In **Audible Library**, use **Open Libation**
  to add your Audible account, then load or refresh the library and queue titles. An existing
  Libation installation can also be detected or selected in Settings. Libation uses its own
  Books folder and settings.
- Pause or start the queue and inspect each item's progress and log. Unfinished jobs reappear
  after restart and wait for you to start the queue. yt-dlp can resume partial downloads.
- Tools checks official releases and verifies SHA-256 before installing. Updates wait for
  running downloads to finish.

## Install or upgrade

Get the setup executable from [GitHub Releases](https://github.com/ianrastall/universal-video-downloader/releases).
Run it and open **Universal Video Downloader** from the Start menu. The per-user installer
supports Windows 10 1809 and later and Windows 11 on x64. The Titania installer upgrades the
Jupiter installation in place and uses the same Start and taskbar identity.

The app imports download and clipboard preferences the first time it runs. The queue, tools,
and media stay in their current locations. Preferences use QSettings under
HKCU\Software\Titania\Universal Video Downloader. Queue and managed tools remain under
%LOCALAPPDATA%\UniversalVideoDownloader. Set UVD_HOME to use a different data folder,
including isolated preferences. The default download folder is Videos\yt-dlp.

## Build and test

Activate the Titania toolchain (MSVC 14.52, Qt 6.12, CMake, Ninja, and vcpkg). Rust is pinned
in rust-toolchain.toml. Install Inno Setup 6 to package the release.

~~~powershell
. D:\titania\toolchain\Enter-Toolchain.ps1
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
.\installer\build.ps1
ctest --preset windows-msvc-release
~~~

The release command produces build\installer\UniversalVideoDownloaderSetup.exe and
SHA256SUMS.txt. Run installer\test.ps1 to verify installation and removal under a Windows
account without an existing installation. See [architecture](docs/architecture.md) and
[third-party software](THIRD_PARTY.md).

Report reproducible defects in [Issues](https://github.com/ianrastall/universal-video-downloader/issues).
Remove private URLs, cookies and personal paths before sharing download logs.
