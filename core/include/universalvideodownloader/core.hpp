#pragma once

#include "core.h"
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace universalvideodownloader {

using Strings = std::vector<std::string>;
enum class Mode { Video, Audio, Gallery, TwitchVideo, TwitchChat, TwitchChatVideo, Audiobook };
constexpr std::string_view modeNames[]{"Video", "Audio", "Gallery", "TwitchVideo", "TwitchChat", "TwitchChatVideo", "Audiobook"};
std::string_view modeName(Mode mode);
std::optional<Mode> readMode(std::string_view name);

struct DownloadOptions {
    std::string directory;
    std::string outputTemplate = "%(title)s [%(id)s].%(ext)s";
    std::string container = "mkv";
    int height = 0;
    std::string audio = "best";
    bool metadata = true;
    bool thumbnail = true;
    bool subtitles = false;
    std::string languages = "en.*";
    bool singleVideo = true;
    bool archive = false;
    std::string cookies, rate, extra;
};

struct TwitchTarget {
    std::string id;
    bool clip;
    std::string url() const;
};

Strings links(std::string_view text, std::string_view html = {});
std::string linkKey(std::string_view url, Mode mode = Mode::Video);
bool clipboardLink(std::string_view url, bool any, const Strings& sites);
std::optional<TwitchTarget> twitchTarget(std::string_view url);
Strings splitArguments(std::string_view text);
Strings ytArguments(const DownloadOptions& options, Mode mode, std::string_view url,
                    std::string_view ffmpegDirectory, std::string_view deno);
bool parseLine(std::string_view line, bool stderrLine, const std::function<void(const uvd_event&)>& receive);
std::string checksum(std::string_view sums, std::string_view asset);
}
