#include "util/distribution.hpp"

#include <algorithm>
#include <cstddef>

#include "util/fs.hpp"
#include "util/text.hpp"

namespace mud {
namespace {

Distribution distribution_named(std::string_view word) {
  if (word == "debian" || word == "ubuntu") return Distribution::debian;
  if (word == "fedora" || word == "rhel") return Distribution::fedora;
  if (word == "suse" || word == "opensuse") return Distribution::suse;
  if (word == "arch") return Distribution::arch;
  if (word == "alpine") return Distribution::alpine;
  return Distribution::other;
}

} // namespace

Distribution distribution_of(std::string_view os_release) {
  // Amazon Linux 2023 has dnf, 2 has not; both derive from fedora.
  const auto says = [&](std::string_view key, std::string_view value) {
    return std::ranges::any_of(lines_of(os_release), [&](std::string_view line) {
      return line.starts_with(key) && has_word(line.substr(key.size()), value) &&
             line.substr(key.size()).find_first_not_of("\"'" + std::string(value)) ==
                 std::string_view::npos;
    });
  };
  if (says("ID=", "amzn") && says("VERSION_ID=", "2")) return Distribution::amazon2;
  // ID names the distribution and ID_LIKE the ones it derives from, nearest first, e.g.
  //   ID=linuxmint
  //   ID_LIKE="ubuntu debian"
  while (!os_release.empty()) {
    std::string_view line = os_release.substr(0, os_release.find('\n'));
    os_release.remove_prefix(std::min(line.size() + 1, os_release.size()));
    if (!line.starts_with("ID=") && !line.starts_with("ID_LIKE=")) {
      continue;
    }
    line.remove_prefix(line.find('=') + 1);
    while (true) {
      const std::size_t begin = line.find_first_not_of(" \"'\r");
      if (begin == std::string_view::npos) {
        break;
      }
      line.remove_prefix(begin);
      const std::string_view word = line.substr(0, line.find_first_of(" \"'\r"));
      line.remove_prefix(word.size());
      if (const Distribution found = distribution_named(word); found != Distribution::other) {
        return found;
      }
    }
  }
  return Distribution::other;
}

std::string host_os_release() {
#ifdef __linux__
  if (auto text = read_file("/etc/os-release")) {
    return *text;
  }
  return read_file("/usr/lib/os-release").value_or("");
#else
  return {};
#endif
}

std::string_view name_in(const PackageNames& names, Distribution distribution) {
  switch (distribution) {
  case Distribution::debian: return names.debian;
  case Distribution::fedora:
  case Distribution::amazon2: return names.fedora;
  case Distribution::suse: return names.suse;
  case Distribution::arch: return names.arch;
  case Distribution::alpine: return names.alpine;
  case Distribution::other: break;
  }
  return {};
}

std::string install_command(Distribution distribution, std::string_view packages) {
  constexpr PackageNames commands = {"sudo apt install ", "sudo dnf install ",
                                     "sudo zypper install ", "sudo pacman -S ", "apk add "};
  const std::string_view command = distribution == Distribution::amazon2
                                       ? "sudo yum install "
                                       : name_in(commands, distribution);
  return command.empty() ? std::string() : std::string(command).append(packages);
}

std::string install_help_for(std::string_view program, std::string_view os_release) {
  const std::string command = install_command(distribution_of(os_release), program);
  return command.empty()
             ? "install " + std::string(program) + " with your distribution's package manager"
             : command;
}

} // namespace mud
