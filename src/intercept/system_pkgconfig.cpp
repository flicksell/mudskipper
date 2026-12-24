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

// The lines of a .pc file, a line that ends in `\` joined with the next (poppler's Requires.private
// takes three), without a final `\r`.
std::vector<std::string> pc_lines(std::string_view text) {
  std::vector<std::string> lines;
  std::string line;
  bool continued = false;
  std::size_t start = 0;
  while (start < text.size()) {
    std::size_t end = text.find('\n', start);
    if (end == std::string_view::npos) {
      end = text.size();
    }
    std::string_view part = text.substr(start, end - start);
    start = end + 1;
    if (part.ends_with('\r')) {
      part.remove_suffix(1);
    }
    if (!continued) {
      line.clear();
    }
    continued = part.ends_with('\\');
    if (continued) {
      part.remove_suffix(1);
    }
    line += part;
    if (continued) {
      line += ' ';
    } else {
      lines.push_back(line);
    }
  }
  if (continued) {
    lines.push_back(line);
  }
  return lines;
}

// The names `text`, a .pc file, requires.
std::vector<std::string> requires_of(std::string_view text) {
  std::vector<std::string> names;
  for (const std::string& whole : pc_lines(text)) {
    std::string_view line = whole;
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
      // The loader and its headers, when the distribution's packages provide them.
      {"Vulkan", {"vulkan"}, {"vulkan", "vk_video"}},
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

std::string_view system_package_of(std::string_view library) {
  std::string name(library);
  std::ranges::transform(name, name.begin(), [](char c) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  });
  for (const SystemPackage& package : system_packages()) {
    for (const std::string_view pc : package.pc) {
      if (pc.ends_with('*') ? name.starts_with(pc.substr(0, pc.size() - 1))
                            : name == pc || "lib" + name == pc) {
        return package.name;
      }
    }
  }
  return {};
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

std::map<std::string, fs::path> pc_files_in(const std::vector<fs::path>& folders) {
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
  return available;
}

std::map<std::string, fs::path> pc_closure(const std::map<std::string, fs::path>& available,
                                           const std::vector<std::string>& names) {
  std::deque<std::string> pending;
  for (const std::string& name : names) {
    if (name.ends_with('*')) {
      const std::string_view stem = std::string_view(name).substr(0, name.size() - 1);
      for (const auto& [candidate, path] : available) {
        if (candidate.starts_with(stem)) {
          pending.push_back(candidate);
        }
      }
    } else {
      pending.push_back(name);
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

std::map<std::string, fs::path> system_pc_files(const std::vector<fs::path>& folders) {
  std::vector<std::string> names;
  for (const SystemPackage& package : system_packages()) {
    for (const std::string_view name : package.pc) {
      names.emplace_back(name);
    }
  }
  return pc_closure(pc_files_in(folders), names);
}

PcLinks pc_links(std::string_view text) {
  // The variables, then the fields, with ${name} expanded (a few levels deep at most).
  std::map<std::string, std::string> variables;
  std::vector<std::pair<std::string, std::string>> fields;
  for (const std::string& line : pc_lines(text)) {
    const std::size_t mark = line.find_first_of("=:");
    if (mark == std::string::npos || line.starts_with('#')) {
      continue;
    }
    std::string key = line.substr(0, mark);
    std::erase_if(key, is_space);
    std::string value = line.substr(mark + 1);
    (line[mark] == '=' ? variables[key] : fields.emplace_back(key, "").second) = value;
  }
  const auto expand = [&](std::string value) {
    for (int round = 0; round < 8 && value.find("${") != std::string::npos; ++round) {
      std::string out;
      std::size_t pos = 0;
      while (pos < value.size()) {
        const std::size_t open = value.find("${", pos);
        const std::size_t close = open == std::string::npos ? open : value.find('}', open);
        if (close == std::string::npos) {
          out += value.substr(pos);
          break;
        }
        out += value.substr(pos, open - pos);
        const auto it = variables.find(value.substr(open + 2, close - open - 2));
        out += it == variables.end() ? "" : it->second;
        pos = close + 1;
      }
      value = std::move(out);
    }
    return value;
  };
  PcLinks links;
  for (const auto& [key, raw] : fields) {
    const std::string value = expand(raw);
    std::vector<std::string> words;
    std::string word;
    for (const char c : value + " ") {
      if (is_space(c)) {
        if (!word.empty()) {
          words.push_back(word);
        }
        word.clear();
      } else {
        word += c;
      }
    }
    for (const std::string& w : words) {
      if ((key == "Libs" || key == "Libs.private") && w.starts_with("-l") && w.size() > 2) {
        links.libraries.push_back(w.substr(2));
      }
      if (key == "Cflags" && w.starts_with("-I")) {
        // The first folder below an include folder: what the leak checks judge headers by.
        const std::string folder = fs::path(w.substr(2)).generic_string();
        const std::size_t include = folder.find("/include/");
        if (include != std::string::npos) {
          const std::string rest = folder.substr(include + 9);
          const std::string first = rest.substr(0, rest.find('/'));
          if (!first.empty()) {
            links.headers.push_back(first);
          }
        }
      }
    }
  }
  return links;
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
