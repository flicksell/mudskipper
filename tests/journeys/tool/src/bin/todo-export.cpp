// Prints the open tasks as a Markdown list.
#include <fmt/format.h>

#include <todo/store.hpp>

int main(int argc, char** argv) {
  const todo::Store store(argc > 1 ? argv[1] : "todo.json");
  for (const todo::Task& task : store.tasks()) {
    if (!task.done) fmt::print("- [ ] {}\n", task.text);
  }
}
