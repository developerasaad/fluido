// Every widget of Fluido in one app. Port of
// examples/showcase/src/main.rs.
//
// ```text
// ./scripts/build.sh --release
// ./build/release/examples/showcase/showcase
// ./build/release/examples/showcase/showcase --capture captures
// ./build/release/examples/showcase/showcase --preview captures/preview
// ```
//
// `--capture DIR` renders every page to PNG without a window and prints
// timings. `--preview DIR` renders the pictures and clips of the preview
// folder. `--motion DIR` renders drops, presses and the album view frame by
// frame. `--quality full|reduced|low` renders them at that quality step.
// `--bench FILE` writes the frame budget, and `--compare BASE HEAD` fails
// when HEAD is more than 15 percent over the budget of BASE. `--describe`
// prints the GPU the headless renders would use, so the build scripts can
// record the renderer; it is the one flag the reference does not have.

#include "bench.hpp"
#include "capture.hpp"
#include "showcase.hpp"

#include <fluido/fluido.hpp>

#include <expected>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

/// The value after `flag`, or "captures" when the flag is last. Nothing when
/// the flag is absent.
std::optional<std::string> folder(const std::vector<std::string>& args, const char* flag) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == flag) {
            if (i + 1 < args.size()) {
                return args[i + 1];
            }
            return std::string("captures");
        }
    }
    return std::nullopt;
}

}  // namespace

int main(int argc, char** argv) {
    const std::vector<std::string> args(argv + (argc > 0 ? 1 : 0), argv + argc);

    if (auto q = folder(args, "--quality")) {
        if (*q == "full") {
            fluido::showcase::capture_quality = fluido::Quality::Full;
        } else if (*q == "reduced") {
            fluido::showcase::capture_quality = fluido::Quality::Reduced;
        } else if (*q == "low") {
            fluido::showcase::capture_quality = fluido::Quality::Low;
        } else {
            fluido::showcase::capture_quality = fluido::Quality::Auto;
        }
    }

    std::optional<std::string> compare_base;
    std::optional<std::string> compare_head;
    bool has_compare = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--compare") {
            has_compare = true;
            if (i + 1 < args.size()) {
                compare_base = args[i + 1];
            }
            if (i + 2 < args.size()) {
                compare_head = args[i + 2];
            }
            break;
        }
    }

    if (args.size() == 2 && args[1] == "--describe") {
        // The environment line of the headless renders, for the scripts.
        auto made = fluido::showcase::Rig::make(64, 64, 1.0f);
        if (!made) {
            std::cerr << made.error() << '\n';
            return 1;
        }
        std::cout << made->host.describe() << '\n';
        return 0;
    }

    std::expected<void, std::string> result;
    if (has_compare) {
        if (compare_base && compare_head) {
            result = fluido::showcase::compare_bench(*compare_base, *compare_head);
        } else {
            result = std::unexpected(std::string(
                "usage: --compare BASE HEAD, each a file or a list of files separated by "
                "commas"));
        }
    } else if (auto bench = folder(args, "--bench")) {
        result = fluido::showcase::run_bench(*bench);
    } else if (auto dir = folder(args, "--capture")) {
        result = fluido::showcase::capture_pages(*dir);
    } else if (auto dir = folder(args, "--preview")) {
        result = fluido::showcase::capture_preview(*dir);
    } else if (auto dir = folder(args, "--motion")) {
        result = fluido::showcase::capture_motion(*dir);
    } else {
        fluido::Options options;
        options.title = "Fluido showcase";
        options.size = {1180.0f, 800.0f};
        fluido::showcase::Showcase app;
        result = fluido::run(std::move(options), app);
    }
    if (!result) {
        std::cerr << result.error() << '\n';
        return 1;
    }
    return 0;
}
