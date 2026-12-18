// File helpers shared across modules.
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "util/result.hpp"

namespace mud {

Result<std::string> read_file(const std::filesystem::path& path);

// Writes atomically (temporary file, then rename), creating parent folders.
Result<void> write_file(const std::filesystem::path& path, std::string_view content);

// Like write_file, but leaves the file untouched when it already holds `content`.
// Returns true when the file was written.
Result<bool> write_file_if_changed(const std::filesystem::path& path, std::string_view content);

// The per-user folder: $MUD_HOME, else ~/.mud, else %LOCALAPPDATA%\mud on Windows.
Result<std::filesystem::path> home_dir();

// Walks up from `start` to the nearest folder containing the manifest.
std::optional<std::filesystem::path> find_project_root(const std::filesystem::path& start);

// Regular files under `root`, recursively, as paths relative to `root` using '/',
// sorted by path. Hidden files and folders (leading '.') are skipped.
// A missing `root` gives an empty list.
std::vector<std::string> list_files(const std::filesystem::path& root);

// `path` relative to `base` with '/' separators on every platform.
std::string generic_relative(const std::filesystem::path& path, const std::filesystem::path& base);

std::optional<std::string> get_env(std::string_view name);

} // namespace mud
