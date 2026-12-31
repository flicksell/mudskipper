#pragma once

#include <mutex>
#include <string>
#include <vector>

#include <crow.h>

namespace notes {

// The notes in memory, asked and changed by requests that run at the same time.
class Notes {
 public:
  int add(std::string text);
  std::vector<std::string> all() const;

 private:
  mutable std::mutex mutex_;
  std::vector<std::string> texts_;
};

// GET /notes answers with every note; POST /notes takes {"text": "..."} and answers with its number.
void routes(crow::SimpleApp& app, Notes& notes);

}  // namespace notes
