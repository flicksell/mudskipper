#include "model/source_kind.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>

namespace mud {

SourceKind source_kind(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  const std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
  const std::size_t dot = name.rfind('.');
  if (dot == std::string_view::npos) return SourceKind::none;
  constexpr std::pair<std::string_view, SourceKind> kinds[] = {
      {"cpp", SourceKind::cxx},      {"cc", SourceKind::cxx},
      {"cxx", SourceKind::cxx},      {"c++", SourceKind::cxx},
      {"c", SourceKind::c},          {"m", SourceKind::objc},
      {"mm", SourceKind::objcxx},    {"S", SourceKind::assembly},
      {"asm", SourceKind::masm},     {"rc", SourceKind::resource},
      {"manifest", SourceKind::resource}};
  for (const auto& [ending, kind] : kinds) {
    if (name.substr(dot + 1) == ending) return kind;
  }
  return SourceKind::none;
}

bool compiled_on(SourceKind kind, std::string_view system) {
  switch (kind) {
  case SourceKind::none: return false;
  case SourceKind::c:
  case SourceKind::cxx: return true;
  case SourceKind::objc:
  case SourceKind::objcxx: return system == "macos";
  case SourceKind::assembly: return system != "windows";
  case SourceKind::masm:
  case SourceKind::resource: return system == "windows";
  }
  return false;
}

bool can_be_program(SourceKind kind) {
  return kind == SourceKind::c || kind == SourceKind::cxx || kind == SourceKind::objc ||
         kind == SourceKind::objcxx;
}

bool is_header(std::string_view path) {
  std::string name(path.substr(path.rfind('/') + 1));
  std::ranges::transform(name, name.begin(), [](unsigned char c) { return std::tolower(c); });
  for (const std::string_view ending :
       {".h", ".hh", ".hpp", ".hxx", ".h++", ".inl", ".ipp", ".tpp", ".inc"}) {
    if (name.size() > ending.size() && name.ends_with(ending)) return true;
  }
  return false;
}

} // namespace mud
