// Notes in a SQLite database: `add <text>`, `list`, `find <text>`. `--check` uses one in memory.
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

#include <sqlite3.h>

class Database {
 public:
  explicit Database(const std::string& path) {
    sqlite3* opened = nullptr;
    const int result = sqlite3_open(path.c_str(), &opened);
    handle_.reset(opened);
    check(result);
    run("CREATE TABLE IF NOT EXISTS notes (id INTEGER PRIMARY KEY, text TEXT NOT NULL)", {}, {});
  }

  using Row = std::function<void(int id, const std::string& text)>;

  int add(const std::string& text) {
    run("INSERT INTO notes (text) VALUES (?1)", text, {});
    return static_cast<int>(sqlite3_last_insert_rowid(handle_.get()));
  }

  // Every note that contains `text`; an empty one is in all of them.
  void find(const std::string& text, const Row& row) {
    run("SELECT id, text FROM notes WHERE instr(lower(text), lower(?1)) > 0 OR ?1 = '' ORDER BY id", text, row);
  }

 private:
  void run(const char* sql, const std::string& argument, const Row& row) {
    sqlite3_stmt* prepared = nullptr;
    check(sqlite3_prepare_v2(handle_.get(), sql, -1, &prepared, nullptr));
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(prepared, &sqlite3_finalize);
    if (sqlite3_bind_parameter_count(prepared) == 1) {
      check(sqlite3_bind_text(prepared, 1, argument.c_str(), -1, SQLITE_TRANSIENT));
    }
    int result = sqlite3_step(prepared);
    for (; result == SQLITE_ROW; result = sqlite3_step(prepared)) {
      if (row) row(sqlite3_column_int(prepared, 0), reinterpret_cast<const char*>(sqlite3_column_text(prepared, 1)));
    }
    if (result != SQLITE_DONE) check(result);
  }

  void check(int result) const {
    if (result != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(handle_.get()));
  }

  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> handle_{nullptr, &sqlite3_close};
};

void print(int id, const std::string& text) { std::cout << id << "  " << text << '\n'; }

int check() {
  Database notes(":memory:");
  notes.add("Buy milk");
  notes.add("Read about mudskippers");
  notes.add("It's a 'quoted' note");
  int found = 0;
  notes.find("MUD", [&found](int id, const std::string& text) {
    print(id, text);
    ++found;
  });
  std::cout << "SQLite " << sqlite3_libversion() << ": " << found << " of 3 notes\n";
  return found == 1 ? 0 : 1;
}

int main(int argc, char** argv) {
  const std::string command = argc > 1 ? argv[1] : "";
  const std::string text = argc > 2 ? argv[2] : "";
  try {
    if (command == "--check") return check();
    if (command == "add" && !text.empty()) {
      std::cout << "note " << Database("notes.db").add(text) << '\n';
    } else if (command == "list" || (command == "find" && !text.empty())) {
      Database("notes.db").find(text, print);
    } else {
      std::cerr << "usage: sqlite-notes add <text> | list | find <text> | --check\n";
      return 64;
    }
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 1;
  }
}
