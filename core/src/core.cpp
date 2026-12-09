#include <universalvideodownloader/core.hpp>

#include <algorithm>
#include <cctype>
#include <exception>
#include <unordered_set>

namespace universalvideodownloader {
namespace {

bool space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool slug(char c)
{
    return digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_';
}

std::string lower(std::string_view s)
{
    std::string result(s);
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    }
    return result;
}

std::string_view trim(std::string_view s)
{
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

std::vector<std::string_view> split(std::string_view s, char delimiter)
{
    std::vector<std::string_view> result;
    while (!s.empty()) {
        const auto end = s.find(delimiter);
        if (end != 0) result.push_back(s.substr(0, end));
        if (end == s.npos) break;
        s.remove_prefix(end + 1);
    }
    return result;
}

struct Url {
    std::string host;
    std::string_view path, query;
};

Url urlParts(std::string_view url)
{
    const auto protocol = url.find("://");
    if (protocol == url.npos) return {};
    const auto scheme = lower(url.substr(0, protocol));
    if (scheme != "https" && scheme != "http") return {};
    url.remove_prefix(protocol + 3);
    const auto authorityEnd = url.find_first_of("/?#");
    auto host = url.substr(0, authorityEnd);
    const auto at = host.rfind('@');
    if (at != host.npos) host.remove_prefix(at + 1);
    host = host.substr(0, host.find(':'));
    if (host.empty() || std::ranges::any_of(host, [](char c) {
        return !slug(c) && c != '.' && static_cast<unsigned char>(c) < 128;
    })) return {};
    Url result{lower(host), {}, {}};
    while (result.host.ends_with('.')) result.host.pop_back();
    if (authorityEnd == url.npos) return result;
    url = url.substr(authorityEnd);
    url = url.substr(0, url.find('#'));
    const auto query = url.find('?');
    result.path = url.substr(0, query);
    if (query != url.npos) result.query = url.substr(query);
    return result;
}

bool hostMatches(std::string_view host, std::string_view domain)
{
    while (domain.starts_with('.')) domain.remove_prefix(1);
    while (domain.ends_with('.')) domain.remove_suffix(1);
    return !domain.empty() && (host == domain || (host.size() > domain.size()
        && host.ends_with(domain) && host[host.size() - domain.size() - 1] == '.'));
}

std::string_view youtubeId(const Url& url)
{
    const auto parts = split(url.path, '/');
    if (parts.empty()) return {};
    const auto first = lower(parts.front());
    std::string_view id;
    if (url.host == "youtu.be" || url.host == "www.youtu.be") {
        id = parts.front();
    } else if (hostMatches(url.host, "youtube.com") || hostMatches(url.host, "youtube-nocookie.com")) {
        if (first == "watch" && !url.query.empty()) {
            for (const auto field : split(url.query.substr(1), '&')) {
                if (field.starts_with("v=")) { id = field.substr(2); break; }
            }
        } else if (parts.size() >= 2 && (first == "shorts" || first == "live" || first == "embed" || first == "v")) {
            id = parts[1];
        }
    }
    return id.size() == 11 && std::ranges::all_of(id, slug) ? id : std::string_view{};
}

constexpr std::string_view sites[]{
    "youtube.com", "youtu.be", "youtube-nocookie.com", "vimeo.com", "dailymotion.com", "dai.ly",
    "twitch.tv", "kick.com", "x.com", "twitter.com", "bsky.app", "threads.net", "threads.com",
    "tiktok.com", "instagram.com", "facebook.com", "fb.watch", "reddit.com", "redd.it",
    "soundcloud.com", "bandcamp.com", "mixcloud.com", "bilibili.com", "b23.tv", "nicovideo.jp", "nico.ms",
    "rumble.com", "odysee.com", "bitchute.com", "streamable.com", "archive.org", "vk.com", "vkvideo.ru", "ok.ru",
    "ted.com", "nebula.tv", "floatplane.com", "dropout.tv", "imgur.com", "9gag.com", "pinterest.com",
    "bbc.co.uk", "arte.tv", "ardmediathek.de", "zdf.de", "cbc.ca", "nhk.or.jp"
};

std::string clean(std::string_view candidate)
{
    candidate = trim(candidate);
    const auto excess = std::ranges::count(candidate, ')') - std::ranges::count(candidate, '(');
    auto closers = excess;
    while (!candidate.empty()) {
        const char end = candidate.back();
        if (std::string_view(".,;:!?*'\"").contains(end) || (end == ')' && closers-- > 0)) {
            candidate.remove_suffix(1);
        } else break;
    }
    std::string result(candidate);
    if (lower(candidate.substr(0, 4)) == "www.") result.insert(0, "https://");
    const auto parts = urlParts(result);
    if (parts.host.empty() || (!parts.host.contains('.') && parts.host != "localhost")) return {};
    return result;
}

} // namespace

std::string_view modeName(Mode mode) { return modeNames[static_cast<size_t>(mode)]; }

std::optional<Mode> readMode(std::string_view name)
{
    for (size_t i = 0; i < std::size(modeNames); ++i) {
        if (modeNames[i] == name) return static_cast<Mode>(i);
    }
    return std::nullopt;
}

std::string TwitchTarget::url() const { return (clip ? "https://clips.twitch.tv/" : "https://www.twitch.tv/videos/") + id; }

std::optional<TwitchTarget> twitchTarget(std::string_view url)
{
    const auto parts = urlParts(url);
    const auto path = split(parts.path, '/');
    const auto isSlug = [](std::string_view value) { return value.size() <= 128 && std::ranges::all_of(value, slug); };
    if (parts.host == "clips.twitch.tv" && path.size() == 1 && isSlug(path[0])) {
        return TwitchTarget{std::string(path[0]), true};
    }
    if (parts.host == "twitch.tv" || parts.host == "www.twitch.tv" || parts.host == "m.twitch.tv") {
        if (path.size() == 2 && path[0] == "videos" && path[1].size() <= 20 && std::ranges::all_of(path[1], digit)) {
            return TwitchTarget{std::string(path[1]), false};
        }
        if (path.size() == 3 && path[1] == "clip" && isSlug(path[2])) return TwitchTarget{std::string(path[2]), true};
    }
    return std::nullopt;
}

std::string linkKey(std::string_view url, Mode mode)
{
    const auto prefix = mode == Mode::Video || mode == Mode::Audio ? std::string{} : std::string(modeName(mode)) + ':';
    if (mode >= Mode::TwitchVideo && mode <= Mode::TwitchChatVideo) {
        if (const auto target = twitchTarget(url)) return prefix + target->url();
    }
    auto parts = urlParts(url);
    if (parts.host.empty()) return prefix + std::string(trim(url));
    if (auto id = youtubeId(parts); !id.empty()) return prefix + "youtube:" + std::string(id);
    if (parts.host.starts_with("www.")) parts.host.erase(0, 4);
    while (parts.path.ends_with('/')) parts.path.remove_suffix(1);
    return prefix + parts.host + std::string(parts.path) + std::string(parts.query);
}

Strings links(std::string_view text, std::string_view html)
{
    Strings result;
    std::unordered_set<std::string> seen;
    const auto add = [&](std::string_view candidate) {
        auto url = clean(candidate);
        if (!url.empty() && seen.insert(linkKey(url)).second) result.push_back(std::move(url));
    };
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != 'h' && text[i] != 'H' && text[i] != 'w' && text[i] != 'W') continue;
        const auto prefix = lower(text.substr(i, 8));
        const size_t start = prefix.starts_with("https://") ? 8 : prefix.starts_with("http://") ? 7 : prefix.starts_with("www.") ? 4 : 0;
        if (!start) continue;
        auto end = i + start;
        while (end < text.size() && !space(text[end]) && !std::string_view("\"'<>").contains(text[end])
            && !std::string_view("\x60[]{}|\\^").contains(text[end])) ++end;
        add(text.substr(i, end - i));
        i = end - 1;
    }
    const auto markup = lower(html);
    for (size_t i = markup.find("href"); i != markup.npos; i = markup.find("href", i + 4)) {
        auto value = trim(html.substr(i + 4));
        if (!value.starts_with('=')) continue;
        value = trim(value.substr(1));
        if (value.empty() || (value.front() != '\'' && value.front() != '"')) continue;
        const auto end = value.find(value.front(), 1);
        if (end == value.npos) continue;
        std::string decoded(value.substr(1, end - 1));
        for (size_t amp = decoded.find("&amp;"); amp != decoded.npos; amp = decoded.find("&amp;", amp + 1)) {
            decoded.replace(amp, 5, "&");
        }
        add(decoded);
    }
    return result;
}

bool clipboardLink(std::string_view url, bool any, const Strings& extra)
{
    const auto parts = urlParts(url);
    if (parts.host.empty()) return false;
    if (any) return true;
    if (hostMatches(parts.host, "youtube.com") || hostMatches(parts.host, "youtu.be")) {
        if (!youtubeId(parts).empty()) return true;
        const auto path = split(parts.path, '/');
        if (path.empty()) return false;
        const auto first = lower(path.front());
        return first.starts_with('@') || first == "playlist" || first == "channel" || first == "c" || first == "user";
    }
    return std::ranges::any_of(sites, [&](auto site) { return hostMatches(parts.host, site); })
        || std::ranges::any_of(extra, [&](const auto& site) { return hostMatches(parts.host, lower(trim(site))); });
}

Strings splitArguments(std::string_view text)
{
    Strings result;
    std::string argument;
    bool quoted = false, hasToken = false;
    for (const char c : text) {
        if (c == '"') { quoted = !quoted; hasToken = true; }
        else if (space(c) && !quoted) {
            if (hasToken) { result.push_back(std::move(argument)); argument.clear(); hasToken = false; }
        } else { argument += c; hasToken = true; }
    }
    if (hasToken) result.push_back(std::move(argument));
    return result;
}

Strings ytArguments(const DownloadOptions& options, Mode mode, std::string_view url,
                    std::string_view ffmpegDirectory, std::string_view deno)
{
    Strings args{"--newline", "--no-quiet", "--no-simulate", "--color", "no_color",
        "--progress-template", "download:@@P %(progress.downloaded_bytes)s|%(progress.total_bytes)s|%(progress.total_bytes_estimate)s|%(progress.speed)s|%(progress.eta)s",
        "--print", "before_dl:@@T %(title)s", "--print", "after_move:@@F %(filepath)s"};
    const auto add = [&](std::string_view option, std::string_view value) {
        args.emplace_back(option); args.emplace_back(value);
    };
    if (mode == Mode::Video) {
        add("-f", "bv*+ba/b");
        if (options.height > 0) add("-S", "res:" + std::to_string(options.height));
        if (options.container != "auto") add("--merge-output-format", options.container);
        if (options.subtitles) {
            args.emplace_back("--embed-subs");
            if (!options.languages.empty()) add("--sub-langs", options.languages);
        }
    } else {
        add("-f", "ba/b");
        args.emplace_back("-x");
        add("--audio-format", options.audio);
        add("--audio-quality", "0");
    }
    if (options.metadata) args.emplace_back("--embed-metadata");
    if (options.thumbnail) args.emplace_back("--embed-thumbnail");
    if (options.singleVideo) args.emplace_back("--no-playlist");
    if (!options.cookies.empty()) add("--cookies-from-browser", options.cookies);
    if (!options.rate.empty()) add("-r", options.rate);
    add("-o", options.outputTemplate);
    add("-P", options.directory);
    if (options.archive) add("--download-archive", options.directory + "/archive.txt");
    if (!ffmpegDirectory.empty()) add("--ffmpeg-location", ffmpegDirectory);
    if (!deno.empty()) add("--js-runtimes", "deno:" + std::string(deno));
    args.append_range(splitArguments(options.extra));
    add("--", url);
    return args;
}

bool parseLine(std::string_view line, bool stderrLine, const std::function<void(const uvd_event&)>& receive)
{
    struct Context {
        const std::function<void(const uvd_event&)>& receive;
        std::exception_ptr failure;
    } context{receive, {}};
    const auto forward = [](void* raw, const uvd_event* event) noexcept {
        auto& state = *static_cast<Context*>(raw);
        if (!state.failure) {
            try { state.receive(*event); }
            catch (...) { state.failure = std::current_exception(); }
        }
    };
    const auto code = uvd_parse_event(line.empty() ? "" : line.data(), line.size(), stderrLine, forward, &context);
    if (context.failure) std::rethrow_exception(context.failure);
    return code == 0;
}

std::string checksum(std::string_view sums, std::string_view asset)
{
    std::string single;
    int hashes = 0;
    const auto hex = [](char c) { return digit(c) || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'); };
    for (const auto line : split(sums, '\n')) {
        const auto text = trim(line);
        for (size_t first = 0; first < text.size();) {
            if (!hex(text[first])) { ++first; continue; }
            auto end = first + 1;
            while (end < text.size() && hex(text[end])) ++end;
            if (end - first == 64) {
                const auto digest = lower(text.substr(first, 64));
                // sha256sum and Get-FileHash can report a path instead of a basename.
                for (auto position = text.find(asset); position != text.npos; position = text.find(asset, position + 1)) {
                    const auto after = position + asset.size();
                    const bool preceded = position == 0 || space(text[position - 1]) ||
                        std::string_view("*/\\(").contains(text[position - 1]);
                    const bool followed = after == text.size() || space(text[after]) || text[after] == ')';
                    if (preceded && followed) return digest;
                }
                ++hashes;
                single = digest;
            }
            first = end;
        }
    }
    return hashes == 1 ? single : std::string{};
}
}
