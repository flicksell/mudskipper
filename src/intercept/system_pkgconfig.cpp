#include "intercept/system_pkgconfig.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "util/fs.hpp"

namespace mud {

namespace {

namespace fs = std::filesystem;

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

// The package names of a Requires value: "a >= 1.0, b c<2" gives a, b, c.
std::vector<std::string> required_names(std::string_view value) {
  std::vector<std::string> words;
  std::string word;
  for (const char c : value) {
    if (c == ',' || is_space(c)) {
      if (!word.empty()) {
        words.push_back(word);
        word.clear();
      }
    } else {
      word += c;
    }
  }
  if (!word.empty()) {
    words.push_back(word);
  }
  std::vector<std::string> names;
  bool version_next = false;
  for (const std::string& w : words) {
    const std::size_t op = w.find_first_of("<>=!");
    if (op == 0) {
      // "op version", or "opversion".
      version_next = w.find_first_not_of("<>=!") == std::string::npos;
      continue;
    }
    if (version_next) {
      version_next = false;
      continue;
    }
    std::string name = w.substr(0, op);
    if (name.find('$') == std::string::npos) {
      names.push_back(std::move(name));
    }
    // "name>=" is followed by its version.
    version_next = op != std::string::npos && w.find_first_not_of("<>=!", op) == std::string::npos;
  }
  return names;
}

// The names `text`, a .pc file, requires.
std::vector<std::string> requires_of(std::string_view text) {
  std::vector<std::string> names;
  std::size_t start = 0;
  while (start < text.size()) {
    std::size_t end = text.find('\n', start);
    if (end == std::string_view::npos) {
      end = text.size();
    }
    std::string_view line = text.substr(start, end - start);
    start = end + 1;
    while (!line.empty() && is_space(line.front())) {
      line.remove_prefix(1);
    }
    for (const std::string_view key : {"Requires:", "Requires.private:"}) {
      if (line.starts_with(key)) {
        for (std::string& name : required_names(line.substr(key.size()))) {
          names.push_back(std::move(name));
        }
      }
    }
  }
  return names;
}

bool under(const fs::path& path, const fs::path& root) {
  const fs::path relative = path.lexically_normal().lexically_relative(root);
  return !relative.empty() && *relative.begin() != "..";
}

// The folders of `candidates` that are the platform's, each once.
std::vector<fs::path> platform_folders(const std::vector<fs::path>& candidates) {
  std::vector<fs::path> folders;
  for (const fs::path& candidate : candidates) {
    const bool platform = under(candidate, "/usr") || under(candidate, "/lib") ||
                          under(candidate, "/lib64");
    if (candidate.is_absolute() && platform && !under(candidate, "/usr/local") &&
        std::ranges::find(folders, candidate) == folders.end()) {
      folders.push_back(candidate);
    }
  }
  return folders;
}

} // namespace

const std::vector<SystemPackage>& system_packages() {
  // The X11 names are what FindX11 looks for, less Xft, whose .pc requires freetype and
  // fontconfig, which are not the platform's.
  static const std::vector<SystemPackage> table = {
      {"OpenGL",
       {"gl", "opengl", "glu", "glesv1_cm", "glesv2"},
       {"GL", "GLES", "GLES2", "GLES3", "KHR"}},
      {"GLX", {"glx"}, {"GL"}},
      {"EGL", {"egl"}, {"EGL", "KHR"}},
      {"X11",
       {"x11",       "x11-xcb",  "xau",     "xdmcp",     "xext",     "xrandr",  "xrender",
        "xcursor",   "xi",       "xinerama", "xfixes",   "xscrnsaver", "xxf86vm", "xtst",
        "xcomposite", "xdamage", "xkbfile", "xpresent",  "xshmfence", "xt",     "xmu",
        "xpm",       "ice",      "sm",      "xv",        "xres",     "xcb",     "xcb-*"},
       {"X11", "xcb"}},
      {"Wayland",
       {"wayland-client", "wayland-server", "wayland-cursor", "wayland-egl", "wayland-scanner",
        "wayland-protocols"},
       {"wayland-*"}},
      {"ALSA", {"alsa"}, {"alsa"}},
      {"PulseAudio", {"libpulse", "libpulse-simple"}, {"pulse"}},
      {"PipeWire", {"libpipewire-0.3", "libspa-0.2"}, {"pipewire-*", "spa-*"}},
      {"udev", {"libudev"}, {"libudev.h"}},
      {"DBus1", {"dbus-1"}, {"dbus-1.0"}},
      {"xkbcommon", {"xkbcommon", "xkbcommon-x11"}, {"xkbcommon"}},
      {"UUID", {"uuid"}, {"uuid"}},
  };
  return table;
}

std::vector<fs::path> system_pc_folders(const std::optional<std::string>& pc_path) {
  std::vector<fs::path> candidates;
  if (pc_path) {
    std::string item;
    for (const char c : *pc_path + ":") {
      if (c == ':' || c == '\n' || c == '\r') {
        if (!item.empty()) {
          candidates.emplace_back(item);
        }
        item.clear();
      } else {
        item += c;
      }
    }
  }
  // A pkg-config that is not the platform's (Linuxbrew's) names only folders that are not the
  // platform's either: the standard folders then.
  std::vector<fs::path> folders = platform_folders(candidates);
  if (folders.empty()) {
    folders = platform_folders(
        {"/usr/lib/x86_64-linux-gnu/pkgconfig", "/usr/lib/aarch64-linux-gnu/pkgconfig",
         "/usr/lib64/pkgconfig", "/usr/lib/pkgconfig", "/usr/share/pkgconfig"});
  }
  return folders;
}

std::map<std::string, fs::path> system_pc_files(const std::vector<fs::path>& folders) {
  // Every .pc file the folders hold; the first of a name wins.
  std::map<std::string, fs::path> available;
  for (const fs::path& folder : folders) {
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
      const fs::path& path = it->path();
      if (path.extension() == ".pc") {
        available.emplace(path.stem().string(), path);
      }
    }
  }

  std::deque<std::string> pending;
  for (const SystemPackage& package : system_packages()) {
    for (const std::string_view name : package.pc) {
      if (name.ends_with('*')) {
        const std::string_view stem = name.substr(0, name.size() - 1);
        for (const auto& [candidate, path] : available) {
          if (candidate.starts_with(stem)) {
            pending.push_back(candidate);
          }
        }
      } else {
        pending.emplace_back(name);
      }
    }
  }

  std::map<std::string, fs::path> chosen;
  while (!pending.empty()) {
    const std::string name = pending.front();
    pending.pop_front();
    const auto it = available.find(name);
    if (it == available.end() || chosen.contains(name)) {
      continue;
    }
    chosen.emplace(name, it->second);
    auto text = read_file(it->second);
    if (!text) {
      continue;
    }
    for (std::string& required : requires_of(*text)) {
      pending.push_back(std::move(required));
    }
  }
  return chosen;
}

Result<void> link_pc_files(const fs::path& folder, const std::map<std::string, fs::path>& files) {
  std::error_code error;
  fs::create_directories(folder, error);
  if (error) {
    return fail("cannot create " + folder.string() + ": " + os_message(error));
  }
  // What is there already and still right is kept: configures of other builds may be reading.
  std::vector<fs::path> present;
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    present.push_back(it->path());
  }
  if (error) {
    return fail("cannot list " + folder.string() + ": " + os_message(error));
  }
  std::set<std::string> kept;
  for (const fs::path& path : present) {
    const std::string stem = path.stem().string();
    const auto wanted = files.find(stem);
    if (path.extension() == ".pc" && wanted != files.end() && fs::is_symlink(path, error) &&
        fs::read_symlink(path, error) == wanted->second && !error) {
      kept.insert(stem);
      continue;
    }
    fs::remove_all(path, error);
    if (error) {
      return fail("cannot remove " + path.string() + ": " + os_message(error));
    }
  }
  for (const auto& [name, target] : files) {
    if (kept.contains(name)) {
      continue;
    }
    if (auto linked = link_pc_file(folder / (name + ".pc"), target); !linked) {
      return linked;
    }
  }
  return {};
}

Result<void> link_pc_file(const fs::path& link, const fs::path& target) {
  std::error_code error;
  fs::create_symlink(target, link, error);
  if (!error) {
    return {};
  }
  // Another mud process refreshing the folder at the same time made the same link.
  std::error_code ignored;
  if (fs::is_symlink(link, ignored) && fs::read_symlink(link, ignored) == target && !ignored) {
    return {};
  }
  return fail("cannot link " + link.string() + " to " + target.string() + ": " + error.message());
}

} // namespace mud
