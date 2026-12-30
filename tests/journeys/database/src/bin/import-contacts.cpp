// Adds a contact for each line `name;mail` of the standard input.
#include <iostream>
#include <string>

#include <contacts/book.hpp>

int main() {
  contacts::Book book("contacts.db");
  int count = 0;
  for (std::string line; std::getline(std::cin, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const std::size_t end = line.find(';');
    if (end == std::string::npos) continue;
    book.add({line.substr(0, end), line.substr(end + 1)});
    ++count;
  }
  std::cout << "imported " << count << "\n";
}
