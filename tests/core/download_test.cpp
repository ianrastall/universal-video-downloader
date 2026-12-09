#include <universalvideodownloader/core.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

using namespace universalvideodownloader;

TEST_CASE("Link extraction deduplicates YouTube forms and decodes HTML query separators")
{
    CHECK(links("(https://youtu.be/dQw4w9WgXcQ). https://www.youtube.com/watch?v=dQw4w9WgXcQ&si=x",
        "<a href='https://vimeo.com/20?x=1&amp;y=2'>Video</a>")
        == Strings{"https://youtu.be/dQw4w9WgXcQ", "https://vimeo.com/20?x=1&y=2"});
    CHECK_FALSE(clipboardLink("https://www.youtube.com/results?query=cats", false, {}));
    CHECK_FALSE(clipboardLink("https://youtube.com.example.org/watch?v=dQw4w9WgXcQ", false, {}));
    CHECK(clipboardLink("https://media.example.org/v/1", false, {"example.org"}));
    CHECK(clipboardLink("https://www.youtube.com/@example", false, {}));
}

TEST_CASE("Twitch modes normalize clips and validate VODs")
{
    CHECK(linkKey("https://www.twitch.tv/c/clip/Ab-c", Mode::TwitchChat)
        == linkKey("https://clips.twitch.tv/Ab-c", Mode::TwitchChat));
    CHECK(linkKey("https://clips.twitch.tv/Ab-c", Mode::TwitchChat)
        != linkKey("https://clips.twitch.tv/Ab-c", Mode::TwitchVideo));
    CHECK(twitchTarget("https://www.twitch.tv/videos/345")->id == "345");
    CHECK_FALSE(twitchTarget("https://www.twitch.tv/videos/-flag"));
}

TEST_CASE("Download arguments retain user options and treat the URL as data")
{
    DownloadOptions options;
    options.directory = "D:/My Videos";
    options.height = 1080;
    options.subtitles = true;
    options.archive = true;
    options.extra = R"(--cookies "some place.txt" "")";
    const auto video = ytArguments(options, Mode::Video, "https://vimeo.com/1", "D:/Tools", "D:/Tools/deno.exe");
    CHECK(std::ranges::search(video, Strings{"-S", "res:1080"}).begin() != video.end());
    CHECK(std::ranges::search(video, Strings{"--embed-subs", "--sub-langs", "en.*"}).begin() != video.end());
    CHECK(std::ranges::search(video, Strings{"--cookies", "some place.txt", "", "--", "https://vimeo.com/1"}).begin() != video.end());
    options.audio = "opus";
    const auto audio = ytArguments(options, Mode::Audio, "https://vimeo.com/1", {}, {});
    CHECK(std::ranges::search(audio, Strings{"--audio-format", "opus"}).begin() != audio.end());
}

TEST_CASE("Native parser preserves event ordering and borrowed UTF-8")
{
    std::vector<int> kinds;
    std::string title;
    CHECK(parseLine("@@F C:/视频/video.mp4", false, [&](const uvd_event& event) {
        kinds.push_back(event.kind);
        if (event.kind == UVD_FILE) title.assign(event.text, event.length);
    }));
    CHECK(kinds == std::vector<int>{UVD_FILE, UVD_LOG});
    CHECK(title == "C:/视频/video.mp4");
    CHECK(parseLine("@@P 100|NA|400|NaN|2", false, [&](const uvd_event& event) {
        CHECK(event.kind == UVD_PROGRESS);
        CHECK(event.total == 400);
        CHECK(std::isnan(event.speed));
    }));
    CHECK_FALSE(parseLine("\xff", false, [](const uvd_event&) {}));
}

TEST_CASE("Checksum lookup selects the named asset")
{
    const std::string digest(64, 'a'), other(64, 'b');
    CHECK(checksum(other + "  readme\n" + digest + " *yt-dlp.exe\r\n", "yt-dlp.exe") == digest);
    CHECK(checksum(digest + "\n", "deno.zip") == digest);
    CHECK(checksum("Algorithm : SHA256\r\nHash : " + digest + "\r\nPath : C:\\release\\deno.zip\r\n", "deno.zip") == digest);
    CHECK(checksum(other + " readme\n" + digest + " other", "missing").empty());
}
