#include <exception>
#include <string>

#include <CLI/CLI.hpp>
#include <fmt/format.h>
#include <tabulate/table.hpp>

#include <todo/store.hpp>

int main(int argc, char** argv) {
  CLI::App app{"Keeps a list of things to do"};
  std::string file = "todo.json";
  app.add_option("--file", file, "Where the list is kept")->capture_default_str();
  app.require_subcommand(1);

  std::string text;
  std::string priority = "normal";
  CLI::App* add = app.add_subcommand("add", "Add a task");
  add->add_option("text", text, "What to do")->required();
  add->add_option("--priority", priority)->check(CLI::IsMember({"low", "normal", "high"}));

  int id = 0;
  CLI::App* done = app.add_subcommand("done", "Finish a task");
  done->add_option("id", id)->required();

  bool all = false;
  CLI::App* list = app.add_subcommand("list", "Show the tasks");
  list->add_flag("--all", all, "Show finished ones too");

  CLI11_PARSE(app, argc, argv);

  try {
    todo::Store store(file);
    if (*add) {
      const todo::Task& task = store.add(text, priority);
      fmt::print("added {}: {}\n", task.id, task.text);
      store.save();
    } else if (*done) {
      if (!store.finish(id)) {
        fmt::print(stderr, "there is no task {}\n", id);
        return 1;
      }
      fmt::print("finished {}\n", id);
      store.save();
    } else {
      tabulate::Table table;
      table.add_row({"id", "done", "priority", "task"});
      for (const todo::Task& task : store.tasks()) {
        if (task.done && !all) continue;
        table.add_row({std::to_string(task.id), task.done ? "yes" : "no", task.priority, task.text});
      }
      fmt::print("{}\n", table.str());
    }
  } catch (const std::exception& error) {
    fmt::print(stderr, "todo: {}\n", error.what());
    return 1;
  }
}
