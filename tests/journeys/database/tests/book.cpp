#include <cstdio>
#include <filesystem>
#include <string>

#include <gtest/gtest.h>

#include <contacts/book.hpp>

class BookTest : public testing::Test {
 protected:
  void SetUp() override { std::filesystem::remove(file_); }
  void TearDown() override { std::filesystem::remove(file_); }
  std::string file_ = (std::filesystem::temp_directory_path() / "contacts-test.db").string();
};

TEST_F(BookTest, FindsWhatWasAdded) {
  contacts::Book book(file_);
  book.add({"Ada", ""});
  book.add({"Grace", ""});
  ASSERT_EQ(book.find("ra").size(), 1U);
  EXPECT_EQ(book.find("ra")[0].name, "Grace");
}

TEST_F(BookTest, AnOldFileIsBroughtUpToDate) {
  {
    SQLite::Database old(file_, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
    old.exec("CREATE TABLE contact (id INTEGER PRIMARY KEY, name TEXT NOT NULL)");
    old.exec("INSERT INTO contact (name) VALUES ('Ada')");
    old.exec("PRAGMA user_version = 1");
  }
  contacts::Book book(file_);
  EXPECT_EQ(book.version(), contacts::newest_version());
  EXPECT_EQ(book.find("").size(), 1U);
}
