#include <orchard/store.hpp>
#include <nlohmann/json.hpp>
#include <sqlite3.h>
#include <zlib.h>
#include <stdexcept>
Store::Store(const std::string& f) : db_(nullptr) {
  if (sqlite3_open(f.c_str(), &db_) != SQLITE_OK) throw std::runtime_error("open");
  sqlite3_exec(db_, "create table if not exists apple(kind text, kilos int)", nullptr, nullptr, nullptr);
}
Store::~Store() { sqlite3_close(db_); }
void Store::add(const Apple& a) {
  sqlite3_stmt* s;
  sqlite3_prepare_v2(db_, "insert into apple values(?,?)", -1, &s, nullptr);
  sqlite3_bind_text(s, 1, a.kind.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int(s, 2, a.kilos);
  sqlite3_step(s); sqlite3_finalize(s);
}
std::vector<Apple> Store::all() const {
  std::vector<Apple> r; sqlite3_stmt* s;
  sqlite3_prepare_v2(db_, "select kind,kilos from apple", -1, &s, nullptr);
  while (sqlite3_step(s) == SQLITE_ROW) r.push_back({reinterpret_cast<const char*>(sqlite3_column_text(s, 0)), sqlite3_column_int(s, 1)});
  sqlite3_finalize(s); return r;
}
std::string Store::json() const {
  nlohmann::json j = nlohmann::json::array();
  for (auto& a : all()) j.push_back({{"kind", a.kind}, {"kilos", a.kilos}});
  return j.dump();
}
unsigned long checksum(const std::string& t) { return crc32(0, reinterpret_cast<const Bytef*>(t.data()), static_cast<uInt>(t.size())); }
