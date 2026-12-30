#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// A plugin that is loaded from a file, and stays loaded as long as this lives.
class Plugin {
 public:
  explicit Plugin(const std::filesystem::path& file);
  std::string name() const;
  std::string apply(const std::string& text) const;

 private:
  void* find(const char* function) const;
  std::shared_ptr<void> library_;
};

// Every plugin in a folder.
std::vector<Plugin> load_all(const std::filesystem::path& folder);
