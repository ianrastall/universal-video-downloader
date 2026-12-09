# Universal Video Downloader handoff

## 0.4.0 · 8 December 2026

The Titania checkout is D:\titania\universal-video-downloader. It continues the original Git
history. Windows setup upgrades the Jupiter AppId in place and keeps the original Windows
AppUserModelID for Start and taskbar pins. Download and clipboard settings import on first run.
Queue and tool files stay under the original app-data path, and unfinished jobs resume on demand.

Libation can be installed from the official Windows x64 Chardonnay ZIP in Tools. UVD verifies
the GitHub SHA-256 and stages the full package so its CLI can load its dependencies. Open Libation
from Audible Library to manage accounts. A configured Libation directory takes precedence over
the managed package. The Libation database and book settings continue to belong to Libation.

## Release verification

- Run both Windows MSVC configure, build, and CTest presets for core, C ABI, CLI, view models,
  window smoke, style, Rust tests, formatting, and Clippy.
- To exercise installed yt-dlp and FFmpeg against generated loopback media, set UVD_TEST_TOOLS
  to the tools folder and UVD_TEST_PYTHON to your Python executable, then run viewmodel_tests.exe
  with the [.media] filter. FFprobe checks the resulting video and audio streams.
- The opt-in [.network] filter verifies and installs yt-dlp, Deno, and Libation into a temporary
  folder and checks the installed versions and Libation CLI help.
- Package with installer/build.ps1. The installer and SHA256SUMS.txt are in build/installer.
  installer/test.ps1 is for a Windows account without an existing installation.
- Both presets passed all 10 checks. The installed 0.3.1 application upgraded in place to
  0.4.0. Settings, queue and the tool manifest had identical hashes after setup. The installed
  app and CLI ran with the Qt SDK removed from PATH, and the Start shortcut opened the new app
  with the original AppUserModelID.

## Performance

Release parser benchmark on this Windows x64 host, MSVC 14.52, Rust 1.97.0.
The command universal-video-downloader-cli bench-parser 1000000 parses seven representative
yt-dlp lines one million times on one thread. It checks counts for all event kinds.
Three runs took 841.5, 771.9, and 790.9 ms for 7 million lines and 11 million events.

The 0.4.2 Release build passed the same corpus and event counts. Its three runs took
812.1, 765.5, and 1026.2 ms. Debug and Release each passed all 10 CTest checks.
