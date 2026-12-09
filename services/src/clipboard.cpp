#include <universalvideodownloader/services.hpp>

#include <Windows.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>

#include <chrono>
#include <thread>

namespace universalvideodownloader {
namespace {

struct ClipboardLock {
    ~ClipboardLock() { CloseClipboard(); }
};

QString readClipboard(UINT format, bool wide)
{
    if (!IsClipboardFormatAvailable(format)) return {};
    const auto handle = GetClipboardData(format);
    if (!handle) return {};
    const auto bytes = GlobalSize(handle);
    const auto buffer = GlobalLock(handle);
    if (!buffer) return {};
    struct Unlock {
        HGLOBAL handle;
        ~Unlock() { GlobalUnlock(handle); }
    } unlock{handle};
    if (bytes > 32 * 1024 * 1024) return {};
    const auto text = wide ? QString::fromWCharArray(static_cast<const wchar_t*>(buffer), static_cast<qsizetype>(bytes / 2))
        : QString::fromUtf8(static_cast<const char*>(buffer), static_cast<qsizetype>(bytes));
    return text.section(QChar::Null, 0, 0);
}

}

ClipboardData currentClipboard(std::stop_token stop)
{
    const auto privateFormat = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    const auto html = RegisterClipboardFormatW(L"HTML Format");
    for (int attempt = 0; attempt < 5; ++attempt) {
        checkStop(stop);
        if (OpenClipboard(nullptr)) {
            const ClipboardLock lock;
            if (IsClipboardFormatAvailable(privateFormat)) return {};
            return {readClipboard(CF_UNICODETEXT, true), readClipboard(html, false)};
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(40 * (attempt + 1)));
    }
    return {};
}

QList<ClipboardData> clipboardHistory(std::stop_token stop)
{
    using namespace winrt::Windows::ApplicationModel::DataTransfer;
    try {
        winrt::init_apartment();
        struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
        if (!Clipboard::IsHistoryEnabled()) throw Failure{"Clipboard history is disabled. Turn it on in Windows Settings."};
        auto result = Clipboard::GetHistoryItemsAsync().get();
        if (result.Status() == ClipboardHistoryItemsResultStatus::AccessDenied) {
            throw Failure{"Windows denied access to clipboard history. Bring this window to the foreground and try again."};
        }
        if (result.Status() != ClipboardHistoryItemsResultStatus::Success) throw Failure{"Clipboard history is unavailable."};
        QList<ClipboardData> entries;
        for (const auto& item : result.Items()) {
            checkStop(stop);
            try {
                const auto view = item.Content();
                if (view.Contains(L"ExcludeClipboardContentFromMonitorProcessing")) continue;
                ClipboardData entry;
                if (view.Contains(StandardDataFormats::Text())) {
                    const auto value = view.GetTextAsync().get();
                    entry.text = QString::fromWCharArray(value.data(), value.size());
                }
                if (view.Contains(StandardDataFormats::Html())) {
                    const auto value = view.GetHtmlFormatAsync().get();
                    entry.html = QString::fromWCharArray(value.data(), value.size());
                }
                entries.append(std::move(entry));
            } catch (const winrt::hresult_error&) {
                // Entries can disappear while Windows transfers their contents.
            }
        }
        return entries;
    } catch (const winrt::hresult_error& error) {
        throw Failure{QString("Could not read Windows clipboard history. %1").arg(QString::fromWCharArray(error.message().c_str()))};
    }
}
}
