// Frame budget: times every page and counts the work of a set of
// interactions (`--bench FILE`), and compares two such files
// (`--compare BASE HEAD`). CI runs both on the commit before a push and on
// the push itself, on the same machine, and fails when the push is more than
// 15 percent slower.
//
// A file has one value per line: kind, name and value, separated by tabs.
// The counts (passes, captured pixels, heap allocations of a frame, frames
// until rest) are the same on every run and fail at 15 percent. Times change
// from run to run: the sum of all pages fails at 15 percent, a single page
// only at twice that, and the time of an interaction is shown but never
// fails. Port of examples/showcase/src/bench.rs.

#pragma once

#include <expected>
#include <string>

namespace fluido::showcase {

/// Writes the frame budget of the showcase to `path`.
std::expected<void, std::string> run_bench(const std::string& path);

/// Compares the runs in `base` with those in `head`, prints every value and
/// fails when one got more than 15 percent worse. Each argument is one file
/// or a list of files separated by commas; of several runs, each value keeps
/// its best.
std::expected<void, std::string> compare_bench(const std::string& base, const std::string& head);

}  // namespace fluido::showcase
