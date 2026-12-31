#include <todo/store.hpp>

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

namespace todo {

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Task, id, text, priority, done)

Store::Store(std::filesystem::path file) : file_(std::move(file)) {
  std::ifstream in(file_);
  if (in) tasks_ = nlohmann::json::parse(in).get<std::vector<Task>>();
}

const Task& Store::add(const std::string& text, const std::string& priority) {
  const int id = tasks_.empty() ? 1 : tasks_.back().id + 1;
  return tasks_.emplace_back(Task{id, text, priority, false});
}

bool Store::finish(int id) {
  const auto found = std::find_if(tasks_.begin(), tasks_.end(), [id](const Task& task) { return task.id == id; });
  if (found == tasks_.end()) return false;
  found->done = true;
  return true;
}

void Store::save() const {
  std::ofstream out(file_);
  out << nlohmann::json(tasks_).dump(2) << "\n";
  if (!out) throw std::runtime_error("cannot write " + file_.string());
}

}  // namespace todo
