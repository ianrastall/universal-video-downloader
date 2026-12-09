# Third-party software

- Qt 6.12.1, dynamically linked (LGPL v3 and applicable module licenses). Download the corresponding [Qt Base source](https://download.qt.io/archive/qt/6.12/6.12.1/submodules/qtbase-everywhere-src-6.12.1.tar.xz) and [Qt SVG source](https://download.qt.io/archive/qt/6.12/6.12.1/submodules/qtsvg-everywhere-src-6.12.1.tar.xz).
- Qt Advanced Docking System 4.5.0 (LGPL 2.1 or later). Download the [pinned source](https://github.com/githubuser0xFFFF/Qt-Advanced-Docking-System/archive/87cffe5d40307c61141c88b88c10c5e7d181d880.zip) and apply the [CMake versioning fix](https://github.com/ianrastall/titania-ui/blob/v0.3.0/cmake/FixAdsVersioning.cmake) used by titania-ui.
- titania-ui v0.3.0 (Unlicense). [Source](https://github.com/ianrastall/titania-ui/tree/v0.3.0)
- miniz 3.1.2 (MIT). [Source](https://github.com/richgel999/miniz/tree/3.1.2)
- Microsoft Visual C++ runtime, redistributed under the Microsoft Visual Studio license terms.
- Catch2 3 (BSL-1.0) is used only for testing.

Setup ships Qt, ADS and miniz as separate DLLs and includes their license texts. Downloader tools
are distributed by their upstream projects and retain their own licenses.

You may replace the LGPL libraries beside the installed executable with compatible modified
builds and run the application with those builds. The source links above provide the code for
those libraries, and the app source and build instructions are in this repository.
