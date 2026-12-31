#pragma once

#include <string>
#include <vector>

#include <SQLiteCpp/SQLiteCpp.h>

namespace contacts {

struct Contact {
  std::string name;
  std::string mail;
};

// The number of the newest form of the tables. A file with an older one is brought up to it.
int newest_version();

class Book {
 public:
  explicit Book(const std::string& file);

  void add(const Contact& contact);
  std::vector<Contact> find(const std::string& part);
  int version();

 private:
  void migrate();
  SQLite::Database database_;
};

}  // namespace contacts
