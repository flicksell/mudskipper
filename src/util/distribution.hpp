// Linux distributions, for the command that installs a package, and where other package managers keep
// theirs: the one place that knows them.
#pragma once
#include <array>
#include <string>
#include <string_view>

namespace mud {

// The folders of libraries that are never the platform's: what is installed by hand, and by Homebrew
// and MacPorts (toolchain.md, "Search restrictions").
inline constexpr std::array<std::string_view, 4> package_manager_folders = {
    "/usr/local", "/opt/homebrew", "/opt/local", "/home/linuxbrew/.linuxbrew"};

// By where a distribution's packages come from; `other` is one that mud does not know.
// `amazon2` has Fedora's packages and only `yum` to install them.
enum class Distribution { other, debian, fedora, suse, arch, alpine, amazon2 };

// The distribution that `os_release`, the text of /etc/os-release, names in ID, or the first one
// known that it derives from, in ID_LIKE.
Distribution distribution_of(std::string_view os_release);

// The text of this machine's os-release file; empty outside Linux and where there is none.
std::string host_os_release();

// What one thing is called in each distribution. Several packages are separated by a blank.
struct PackageNames {
  std::string_view debian, fedora, suse, arch, alpine;
};
// The names in `distribution`; empty for `other`.
std::string_view name_in(const PackageNames& names, Distribution distribution);

// "sudo apt install <packages>"; empty for `other`. Alpine has no sudo unless one is installed.
std::string install_command(Distribution distribution, std::string_view packages);

// The help for a program that this machine does not have and whose package has its name
// everywhere: the command, or to use the system's package manager.
std::string install_help_for(std::string_view program, std::string_view os_release);

} // namespace mud
