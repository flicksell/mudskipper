#pragma once
#include <string>
#include <vector>
struct Apple { std::string kind; int kilos; };
class Store {
 public:
  explicit Store(const std::string& file);
  ~Store();
  void add(const Apple& a);
  std::vector<Apple> all() const;
  std::string json() const;
 private:
  struct sqlite3* db_;
};
unsigned long checksum(const std::string& text);
