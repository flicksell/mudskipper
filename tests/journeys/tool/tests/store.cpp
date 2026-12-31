#include <filesystem>

#include <catch2/catch_test_macros.hpp>

#include <todo/store.hpp>

namespace {

struct TemporaryFile {
  std::filesystem::path path = std::filesystem::temp_directory_path() / "todo-store-test.json";
  TemporaryFile() { std::filesystem::remove(path); }
  ~TemporaryFile() { std::filesystem::remove(path); }
};

}  // namespace

TEST_CASE("tasks are numbered from one") {
  TemporaryFile file;
  todo::Store store(file.path);
  CHECK(store.add("first", "low").id == 1);
  CHECK(store.add("second", "high").id == 2);
}

TEST_CASE("a list is read again as it was saved") {
  TemporaryFile file;
  {
    todo::Store store(file.path);
    store.add("water the plants", "normal");
    REQUIRE(store.finish(1));
    store.save();
  }
  const todo::Store store(file.path);
  REQUIRE(store.tasks().size() == 1);
  CHECK(store.tasks()[0].text == "water the plants");
  CHECK(store.tasks()[0].done);
}

TEST_CASE("a task that is not there cannot be finished") {
  TemporaryFile file;
  todo::Store store(file.path);
  CHECK_FALSE(store.finish(7));
}
