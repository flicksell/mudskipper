#include <notes/api.hpp>

#include <utility>

#include <nlohmann/json.hpp>

namespace notes {

using nlohmann::json;

int Notes::add(std::string text) {
  const std::lock_guard lock(mutex_);
  texts_.push_back(std::move(text));
  return static_cast<int>(texts_.size());
}

std::vector<std::string> Notes::all() const {
  const std::lock_guard lock(mutex_);
  return texts_;
}

static crow::response answer(int code, const json& body) {
  crow::response response(code, body.dump());
  response.set_header("Content-Type", "application/json");
  return response;
}

void routes(crow::SimpleApp& app, Notes& notes) {
  CROW_ROUTE(app, "/notes").methods(crow::HTTPMethod::Get, crow::HTTPMethod::Post)(
      [&notes](const crow::request& request) {
        if (request.method == crow::HTTPMethod::Get) return answer(200, {{"notes", notes.all()}});
        const json body = json::parse(request.body, nullptr, false);
        if (!body.is_object() || !body.contains("text") || !body["text"].is_string()) {
          return answer(400, {{"error", "a note needs a text"}});
        }
        return answer(201, {{"id", notes.add(body["text"].get<std::string>())}});
      });
  CROW_ROUTE(app, "/health")([] { return answer(200, {{"ok", true}}); });
}

}  // namespace notes
