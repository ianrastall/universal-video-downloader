# Native architecture

The Qt Widgets shell uses the shared Titania theme and dock manager. Jobs, Clipboard, Tools and
Audible Library use table models. The view model runs child processes, downloads and clipboard
reads on worker threads, applies process results on the GUI thread and serializes persistence
through a dedicated writer. It holds tool updates until running downloads and Libation work end.
A download runs in a Windows job object configured to terminate its child tree on cancellation.

The Qt-free C++ core builds arguments, filters links and identifies Twitch targets. The statically
linked Rust parser emits events synchronously through core.h. It catches Rust panics and uses
a C-layout event with borrowed text and an explicit length. The public C ABI lives in core_c.

Tool downloads use WinHTTP and verify upstream SHA-256 before unpacking. Miniz extracts selected
ZIP entries into staging. The tool service restores earlier files if publication fails. User
preferences use QSettings. Queue writes are atomic and retain the Jupiter format for upgrades.
