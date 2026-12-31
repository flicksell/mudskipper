#include <exception>
#include <iostream>
#include <string>

#include <fmt/format.h>

#include <contacts/book.hpp>

int main(int argc, char** argv) {
  const std::string what = argc > 1 ? argv[1] : "";
  try {
    contacts::Book book("contacts.db");
    if (what == "add" && argc > 2) {
      book.add({argv[2], argc > 3 ? argv[3] : ""});
    } else if (what == "find") {
      for (const contacts::Contact& contact : book.find(argc > 2 ? argv[2] : "")) {
        fmt::print("{:<20} {}\n", contact.name, contact.mail);
      }
    } else if (what == "version") {
      std::cout << "tables of version " << book.version() << ", SQLite " << SQLite::getLibVersion() << "\n";
    } else {
      std::cerr << "usage: contacts add <name> [<mail>] | find [<part>] | version\n";
      return 2;
    }
  } catch (const std::exception& error) {
    std::cerr << "contacts: " << error.what() << "\n";
    return 1;
  }
}
