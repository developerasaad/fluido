// The frame budget. Port of examples/showcase/src/bench.rs.

#include "bench.hpp"

#include "allocations.hpp"
#include "capture.hpp"
#include "pages.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace fluido::showcase {

namespace {

/// How much worse a value may get before the comparison fails.
constexpr double ALLOWED = 0.15;

/// Frames timed per round, and rounds per page. A page keeps the median of
/// each round and the fastest of the rounds, which is steady even on a busy
/// machine.
constexpr std::size_t FRAMES = 15;
constexpr std::size_t ROUNDS = 3;

/// The longest an interaction may take to come to rest, in seconds.
constexpr double MAX_SECONDS = 6.0;

/// Time of the last frame in milliseconds: on the GPU where it can be
/// measured, else from start to finish on the CPU.
double frame_ms(const Rig& rig, double wall) {
    return rig.host.info.gpu.gpu_ms_last ? static_cast<double>(*rig.host.info.gpu.gpu_ms_last)
                                         : wall;
}

double step_timed(Rig& rig, const std::vector<Event>& events) {
    const auto start = std::chrono::steady_clock::now();
    rig.step(events);
    const double wall =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() * 1000.0;
    return frame_ms(rig, wall);
}

double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

/// Values of one run, by kind and name.
struct Sheet {
    void add(const std::string& kind, const std::string& name, double value) {
        lines.emplace_back(kind, name, value);
    }

    std::vector<std::tuple<std::string, std::string, double>> lines;
};

/// Runs frames until the window would sleep and returns how many frames a
/// window draws on the way, and their time. A frame is drawn when the one
/// before asked for it, or when a frame asked for later is due.
std::pair<double, double> until_rest(Rig& rig) {
    const double start = rig.host.ctx.time;
    double frames = 1.0;
    double ms = frame_ms(rig, 0.0);
    int quiet = 0;
    std::pair<bool, std::optional<double>> wanted{
        rig.host.ctx.wants_repaint(), rig.host.ctx.repaint_deadline()};
    while (rig.host.ctx.time - start < MAX_SECONDS && quiet < 6) {
        const double now = rig.host.ctx.time + DT;
        const bool drawn =
            wanted.first || (wanted.second.has_value() && *wanted.second <= now + 1e-6);
        const double t = step_timed(rig, {});
        if (drawn) {
            frames += 1.0;
            ms += t;
            quiet = 0;
        } else {
            ++quiet;
        }
        wanted = {rig.host.ctx.wants_repaint(), rig.host.ctx.repaint_deadline()};
    }
    return {frames, ms};
}

/// Runs one frame with `events` and then until the window would sleep.
void interaction(Sheet& sheet, Rig& rig, const char* name, const std::vector<Event>& events) {
    rig.step(events);
    const auto [frames, ms] = until_rest(rig);
    sheet.add("frames", name, frames);
    sheet.add("motion_ms", name, ms);
    std::printf("%-20s %4.0f frames, %7.1f ms\n", name, frames, ms);
}

/// Presses `offset` away from the middle of the marked widget and returns
/// the release, for `interaction`.
std::vector<Event> click(Rig& rig, const char* mark, const Vec2& offset) {
    rig.move_to(rig.mark(mark) + offset);
    rig.step({Event::pointer_down()});
    return {Event::pointer_up()};
}

/// Reads one or more files written by `run_bench`, separated by commas. Of
/// several runs, each value keeps its best.
std::expected<std::map<std::pair<std::string, std::string>, double>, std::string> read(
    const std::string& list) {
    std::map<std::pair<std::string, std::string>, double> values;
    std::size_t start = 0;
    while (start <= list.size()) {
        std::size_t end = list.find(',', start);
        if (end == std::string::npos) {
            end = list.size();
        }
        const std::string path = list.substr(start, end - start);
        start = end + 1;
        std::ifstream in(path);
        if (!in) {
            return std::unexpected("cannot read " + path);
        }
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') {
                continue;
            }
            const std::size_t first = line.find('\t');
            const std::size_t second =
                first == std::string::npos ? std::string::npos : line.find('\t', first + 1);
            if (second == std::string::npos) {
                return std::unexpected(path + ": cannot read \"" + line + "\"");
            }
            const std::string kind = line.substr(0, first);
            const std::string name = line.substr(first + 1, second - first - 1);
            const std::string value_text = line.substr(second + 1);
            double value = 0.0;
            char* end_of_value = nullptr;
            value = std::strtod(value_text.c_str(), &end_of_value);
            if (end_of_value == value_text.c_str()) {
                return std::unexpected(path + ": cannot read \"" + line + "\"");
            }
            const auto key = std::make_pair(kind, name);
            const auto it = values.find(key);
            if (it == values.end()) {
                values.emplace(key, value);
            } else {
                it->second = std::min(it->second, value);
            }
        }
    }
    return values;
}

/// How much a value of `kind` may grow without counting, on top of
/// `ALLOWED`. Small times jitter by a fraction of a millisecond, and a frame
/// more or less is no regression.
double slack(const std::string& kind) {
    if (kind == "page_ms") {
        return 0.15;
    }
    if (kind == "frames") {
        return 2.0;
    }
    if (kind == "still_kpx" || kind == "captured_kpx") {
        return 32.0;
    }
    if (kind == "shapes") {
        return 8.0;
    }
    if (kind == "allocs") {
        return 16.0;
    }
    return 0.0;
}

/// Formats a value like the reference does: the shortest string that reads
/// back the same double.
std::string format_value(double value) {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
    return std::string(buffer, result.ptr);
}

}  // namespace

std::expected<void, std::string> run_bench(const std::string& path) {
    auto made = Rig::make(1770, 1170, 1.5f);
    if (!made) {
        return std::unexpected(made.error());
    }
    Rig rig = std::move(*made);
    Sheet sheet;
    std::printf("%s at 1770 x 1170\n", rig.host.describe().c_str());

    for (const Page page : page_all()) {
        rig.open(page, wallpaper_for(page));
        const std::string name = page_title(page);
        // What a page at rest draws again, frame after frame.
        rig.step({});
        sheet.add("still_kpx", name, static_cast<double>(rig.host.info.gpu.redrawn_px / 1000));
        rig.host.set_full_redraw(true);
        for (std::size_t i = 0; i < 4; ++i) {
            rig.step({});
        }
        double ms = std::numeric_limits<double>::max();
        for (std::size_t round = 0; round < ROUNDS; ++round) {
            std::vector<double> times;
            times.reserve(FRAMES);
            for (std::size_t i = 0; i < FRAMES; ++i) {
                times.push_back(step_timed(rig, {}));
            }
            ms = std::min(ms, median(std::move(times)));
        }
        const FrameStats gpu = rig.host.info.gpu;
        rig.host.set_full_redraw(false);
        // Allocations of a frame that runs the UI and draws the page in full.
        const std::uint64_t before = allocations();
        rig.host.set_full_redraw(true);
        rig.host.ctx.request_repaint();
        rig.step({});
        rig.host.set_full_redraw(false);
        const std::uint64_t allocs = allocations() - before;
        std::fprintf(stderr, "%-20s %llu allocations\n", name.c_str(),
                     static_cast<unsigned long long>(allocs));
        sheet.add("allocs", name, static_cast<double>(allocs));
        sheet.add("page_ms", name, ms);
        sheet.add("passes", name, static_cast<double>(gpu.passes));
        sheet.add("captured_kpx", name, static_cast<double>(gpu.captured_px / 1000));
        sheet.add("shapes", name, static_cast<double>(gpu.shapes));
        std::printf("%-20s %6.2f ms, %u passes, %llu kpx captured\n", name.c_str(), ms,
                    gpu.passes, static_cast<unsigned long long>(gpu.captured_px / 1000));
    }

    rig.open(Page::Buttons, PETALS);
    rig.app.page = Page::Menus;
    interaction(sheet, rig, "page switch", {});

    rig.open(Page::Buttons, PETALS);
    std::vector<Event> up = click(rig, "regular button", Vec2(0.0f, 0.0f));
    interaction(sheet, rig, "button click", up);

    rig.open(Page::Controls, AURORA);
    up = click(rig, "wifi switch", Vec2(0.0f, 0.0f));
    interaction(sheet, rig, "switch", up);

    rig.open(Page::Selection, RIBBONS);
    up = click(rig, "tab bar", vec2(77.0f, 0.0f));
    interaction(sheet, rig, "tab tap", up);

    rig.open(Page::Menus, PETALS);
    up = click(rig, "options menu", Vec2(0.0f, 0.0f));
    interaction(sheet, rig, "menu open", up);
    interaction(sheet, rig, "menu close", {Event::key(Key::Escape())});

    rig.open(Page::Windows, AURORA);
    up = click(rig, "sheet button", Vec2(0.0f, 0.0f));
    interaction(sheet, rig, "sheet open", up);

    rig.open(Page::Player, DUNES);
    rig.scroll(rig.mark("player content"), -1000.0f);
    up = click(rig, "first album", Vec2(0.0f, 0.0f));
    interaction(sheet, rig, "album open", up);
    up = click(rig, "album back", Vec2(0.0f, 0.0f));
    interaction(sheet, rig, "album close", up);

    std::string out = "# " + rig.host.describe() + "\n";
    for (const auto& [kind, name, value] : sheet.lines) {
        out += kind + "\t" + name + "\t" + format_value(value) + "\n";
    }
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        return std::unexpected("cannot write " + path);
    }
    file.write(out.data(), static_cast<std::streamsize>(out.size()));
    if (!file) {
        return std::unexpected("cannot write " + path);
    }
    return {};
}

std::expected<void, std::string> compare_bench(const std::string& base, const std::string& head) {
    const auto base_values = read(base);
    if (!base_values) {
        return std::unexpected(base_values.error());
    }
    const auto head_values = read(head);
    if (!head_values) {
        return std::unexpected(head_values.error());
    }
    std::vector<std::string> worse;
    std::printf("%-14s %-20s %10s %10s %8s\n", "kind", "name", "base", "head", "change");
    for (const auto& [key, now] : *head_values) {
        const auto& [kind, name] = key;
        const auto before_it = base_values->find(key);
        if (before_it == base_values->end()) {
            std::printf("%-14s %-20s %10s %10.2f      new\n", kind.c_str(), name.c_str(), "",
                        now);
            continue;
        }
        const double before = before_it->second;
        const double change = before > 0.0 ? (now / before - 1.0) * 100.0 : 0.0;
        const double allowed = [&]() {
            if (kind == "page_ms") {
                return 2.0 * ALLOWED;
            }
            if (kind == "motion_ms") {
                return std::numeric_limits<double>::infinity();
            }
            return ALLOWED;
        }();
        const bool over = now > before * (1.0 + allowed) + slack(kind);
        const char* const mark = over ? "  <- over budget" : "";
        std::printf("%-14s %-20s %10.2f %10.2f %+7.1f%%%s\n", kind.c_str(), name.c_str(), before,
                    now, change, mark);
        if (over) {
            char entry[512];
            std::snprintf(entry, sizeof entry, "%s of %s: %.2f -> %.2f", kind.c_str(),
                          name.c_str(), before, now);
            worse.emplace_back(entry);
        }
    }
    // The sum of the page times, on both sides.
    auto page_total = [](const std::map<std::pair<std::string, std::string>, double>& m) {
        double sum = 0.0;
        for (const auto& [key, value] : m) {
            if (key.first == "page_ms") {
                sum += value;
            }
        }
        return sum;
    };
    const double before = page_total(*base_values);
    const double now = page_total(*head_values);
    if (before > 0.0) {
        std::printf("all pages: %.2f ms -> %.2f ms (%+.1f%%)\n", before, now,
                    (now / before - 1.0) * 100.0);
        if (now > before * (1.0 + ALLOWED)) {
            char entry[160];
            std::snprintf(entry, sizeof entry, "all pages: %.2f -> %.2f ms", before, now);
            worse.emplace_back(entry);
        }
    }
    if (worse.empty()) {
        std::puts("Within the frame budget.");
        return {};
    }
    std::string message = "More than 15 percent worse than before:\n";
    for (std::size_t i = 0; i < worse.size(); ++i) {
        if (i > 0) {
            message += "\n";
        }
        message += worse[i];
    }
    return std::unexpected(std::move(message));
}

}  // namespace fluido::showcase
