#include <contacts/book.hpp>

namespace contacts {

// Each step brings a file from the version before it to its own.
static const std::vector<std::string>& steps() {
  static const std::vector<std::string> all{
      "CREATE TABLE contact (id INTEGER PRIMARY KEY, name TEXT NOT NULL)",
      "ALTER TABLE contact ADD COLUMN mail TEXT NOT NULL DEFAULT ''",
  };
  return all;
}

int newest_version() { return static_cast<int>(steps().size()); }

Book::Book(const std::string& file) : database_(file, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE) { migrate(); }

int Book::version() { return database_.execAndGet("PRAGMA user_version").getInt(); }

void Book::migrate() {
  for (int next = version(); next < newest_version(); ++next) {
    SQLite::Transaction transaction(database_);
    database_.exec(steps()[static_cast<std::size_t>(next)]);
    database_.exec("PRAGMA user_version = " + std::to_string(next + 1));
    transaction.commit();
  }
}

void Book::add(const Contact& contact) {
  SQLite::Statement insert(database_, "INSERT INTO contact (name, mail) VALUES (?, ?)");
  insert.bind(1, contact.name);
  insert.bind(2, contact.mail);
  insert.exec();
}

std::vector<Contact> Book::find(const std::string& part) {
  SQLite::Statement query(database_, "SELECT name, mail FROM contact WHERE name LIKE '%' || ? || '%' ORDER BY name");
  query.bind(1, part);
  std::vector<Contact> found;
  while (query.executeStep()) found.push_back({query.getColumn(0).getString(), query.getColumn(1).getString()});
  return found;
}

}  // namespace contacts
