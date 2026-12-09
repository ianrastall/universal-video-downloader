#include <universalvideodownloader/core.hpp>
#include <universalvideodownloader/version.hpp>

#include <array>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iterator>
#include <print>

using namespace universalvideodownloader;

namespace {

int benchmark(std::string_view count)
{
    unsigned repeats = 0;
    const auto number = std::from_chars(count.data(), count.data() + count.size(), repeats);
    if (number.ec != std::errc{} || number.ptr != count.data() + count.size() || !repeats || repeats > 100000000) return 2;
    constexpr std::array<std::string_view, 7> corpus{
        "[info] test: Downloading 2 format(s): 137+251",
        "[download] Destination: video.webm",
        "@@P 1048576|NA|7340032|2097152|3",
        "@@T Test title 视频",
        "[Merger] Merging formats",
        "@@F C:/Videos/Test title.mkv",
        "ERROR: Example failure",
    };
    std::array<unsigned, 8> eventCounts{};
    const auto started = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < repeats; ++i) {
        for (const auto line : corpus) {
            if (!parseLine(line, line.starts_with("ERROR"), [&](const uvd_event& event) {
                ++eventCounts[static_cast<size_t>(event.kind)];
            })) return 1;
        }
    }
    const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    const std::array expected{repeats, repeats, repeats, repeats, repeats, 0u, repeats, 5 * repeats};
    if (eventCounts != expected) return 1;
    std::println("{} lines, {} events, one thread, {:.3f} ms", corpus.size() * repeats, 11 * repeats, seconds * 1000);
    return 0;
}

}

int main(int argc, char* argv[])
{
    const std::string_view command = argc > 1 ? argv[1] : "";
    if (command == "--version") {
        std::println("universal-video-downloader-cli {}", version());
        return 0;
    }
    if (command == "bench-parser" && argc == 3) return benchmark(argv[2]);
    if (command == "links" && argc == 3) {
        std::ifstream file(argv[2], std::ios::binary);
        if (!file) { std::println(stderr, "Could not open {}", argv[2]); return 1; }
        const std::string text{std::istreambuf_iterator<char>(file), {}};
        for (const auto& url : links(text)) std::println("{}", url);
        return 0;
    }
    std::println(stderr, "Usage: universal-video-downloader-cli --version | links <text-file> | bench-parser <repeats>");
    return command.empty() || command == "--help" ? 0 : 2;
}
