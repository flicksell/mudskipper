#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace todo {

struct Task {
  int id = 0;
  std::string text;
  std::string priority = "normal";
  bool done = false;
};

class Store {
 public:
  explicit Store(std::filesystem::path file);

  const Task& add(const std::string& text, const std::string& priority);
  bool finish(int id);
  const std::vector<Task>& tasks() const { return tasks_; }
  void save() const;

 private:
  std::filesystem::path file_;
  std::vector<Task> tasks_;
};

}  // namespace todo
