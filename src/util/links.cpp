#include "util/links.hpp"

#include <algorithm>
#include <iterator>
#include <set>

#include "util/cmake_text.hpp"

namespace mud {
namespace {

constexpr std::string_view framework_flag = "-framework ";

struct PlatformPackage {
  std::string_view name;
  std::string_view target; // empty: OpenMP has one for each language
};
constexpr PlatformPackage platform_packages[] = {
    {"OpenGL", "OpenGL::GL"}, {"OpenMP", ""}, {"Threads", "Threads::Threads"}, {"X11", "X11::X11"}};

const PlatformPackage* package_of(std::string_view link) {
  const auto found = std::ranges::find(platform_packages, link, &PlatformPackage::name);
  return found == std::end(platform_packages) ? nullptr : found;
}

bool is_library_name(std::string_view text) {
  return !text.empty() && std::ranges::all_of(text, [](char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           c == '.' || c == '+' || c == '-';
  });
}

} // namespace

bool is_platform_package(std::string_view link) { return package_of(link) != nullptr; }

std::string_view link_problem(std::string_view link) {
  if (link.starts_with(framework_flag)) {
    link.remove_prefix(framework_flag.size());
  }
  return is_library_name(link) ? "" : "is not the name of a library";
}

std::string link_items(const std::vector<std::string>& links, bool cxx, bool c) {
  std::string out;
  for (const std::string& link : links) {
    if (const PlatformPackage* package = package_of(link)) {
      if (!package->target.empty()) {
        out += ' ' + std::string(package->target);
        continue;
      }
      out += cxx ? " OpenMP::OpenMP_CXX" : "";
      out += c ? " OpenMP::OpenMP_C" : "";
    } else {
      out += ' ' + (link.starts_with(framework_flag) ? cmake_quoted_item(link) : link);
    }
  }
  return out;
}

std::string link_lookups(const std::vector<std::string>& links, std::string_view command) {
  std::set<std::string> packages;
  std::ranges::copy_if(links, std::inserter(packages, packages.end()), is_platform_package);
  std::string out;
  for (const std::string& package : packages) {
    out += std::string(command) + '(' + package +
           (command == "find_package" ? " REQUIRED)\n" : ")\n");
  }
  return out;
}

std::string link_pc_words(const std::vector<std::string>& links) {
  std::string out;
  for (const std::string& link : links) {
    if (link == "Threads" || link == "OpenMP") {
      out += link == "Threads" ? " -pthread" : " -fopenmp";
    } else if (link.starts_with(framework_flag)) {
      // One word: a project that links what pkg-config says gives CMake a list (wrapped.md).
      out += " -Wl,-framework," + link.substr(framework_flag.size());
    } else {
      out += " -l" + (link == "OpenGL" ? std::string("GL") : link);
    }
  }
  return out;
}

} // namespace mud
