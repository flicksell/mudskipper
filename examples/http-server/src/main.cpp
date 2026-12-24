// A small JSON API that keeps notes in memory. `--check` serves one round of requests and stops.
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <httplib.h>
#include <nlohmann/json.hpp>

class Notes {
 public:
  void serve_on(httplib::Server& server) {
    server.Get("/notes", [this](const httplib::Request&, httplib::Response& response) {
      const std::lock_guard lock(mutex_);
      response.set_content(nlohmann::json(notes_).dump(), "application/json");
    });
    server.Post("/notes", [this](const httplib::Request& request, httplib::Response& response) {
      const auto body = nlohmann::json::parse(request.body, nullptr, /*allow_exceptions=*/false);
      if (!body.is_object() || !body.contains("text") || !body["text"].is_string()) {
        response.status = httplib::StatusCode::BadRequest_400;
        response.set_content(R"({"error":"send {\"text\": \"...\"}"})", "application/json");
        return;
      }
      const std::lock_guard lock(mutex_);
      notes_.push_back(body["text"]);
      response.status = httplib::StatusCode::Created_201;
      response.set_content(nlohmann::json{{"id", notes_.size()}}.dump(), "application/json");
    });
  }

 private:
  std::mutex mutex_;  // the server answers from several threads
  std::vector<std::string> notes_;
};

int check(httplib::Server& server) {
  const int port = server.bind_to_any_port("127.0.0.1");  // the system chooses a free one
  if (port < 0) return 1;
  std::thread serving([&server] { server.listen_after_bind(); });
  server.wait_until_ready();

  httplib::Client client("127.0.0.1", port);
  const auto made = client.Post("/notes", R"({"text":"buy milk"})", "application/json");
  const auto refused = client.Post("/notes", "not JSON", "application/json");
  const auto listed = client.Get("/notes");
  server.stop();
  serving.join();

  if (!made || !refused || !listed) return 1;
  std::cout << "POST /notes  " << made->status << ' ' << made->body << '\n'
            << "POST /notes  " << refused->status << ' ' << refused->body << '\n'
            << "GET  /notes  " << listed->status << ' ' << listed->body << '\n';
  return made->status == 201 && refused->status == 400 && listed->body == R"(["buy milk"])" ? 0 : 1;
}

int main(int argc, char** argv) {
  httplib::Server server;
  Notes notes;
  notes.serve_on(server);
  if (argc == 2 && std::string(argv[1]) == "--check") return check(server);

  std::cout << "Serving http://127.0.0.1:8080/notes (Ctrl+C stops it)" << std::endl;
  return server.listen("127.0.0.1", 8080) ? 0 : 1;
}
