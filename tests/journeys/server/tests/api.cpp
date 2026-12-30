#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <string>

#include <nlohmann/json.hpp>

#include <notes/api.hpp>

namespace {

struct Fixture {
  notes::Notes notes;
  crow::SimpleApp app;

  Fixture() {
    app.loglevel(crow::LogLevel::Critical);
    notes::routes(app, notes);
    app.validate();
  }

  crow::response ask(crow::HTTPMethod method, const std::string& url, const std::string& body = "") {
    crow::request request;
    request.method = method;
    request.url = url;
    request.body = body;
    crow::response response;
    app.handle_full(request, response);
    return response;
  }
};

}  // namespace

TEST_CASE_FIXTURE(Fixture, "a note that is sent is kept") {
  const crow::response sent = ask(crow::HTTPMethod::POST, "/notes", R"({"text": "buy milk"})");
  CHECK(sent.code == 201);
  CHECK(nlohmann::json::parse(sent.body)["id"] == 1);
  const crow::response all = ask(crow::HTTPMethod::GET, "/notes");
  CHECK(nlohmann::json::parse(all.body)["notes"][0] == "buy milk");
}

TEST_CASE_FIXTURE(Fixture, "a note without a text is refused") {
  CHECK(ask(crow::HTTPMethod::POST, "/notes", "{}").code == 400);
  CHECK(ask(crow::HTTPMethod::POST, "/notes", "not JSON").code == 400);
}
