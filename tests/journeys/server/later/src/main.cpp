#include <cstdint>
#include <cstdlib>

#include <spdlog/spdlog.h>

#include <notes/api.hpp>

int main(int argc, char** argv) {
  const int port = argc > 1 ? std::atoi(argv[1]) : 8080;
  notes::Notes notes;
  crow::SimpleApp app;
  app.loglevel(crow::LogLevel::Warning);
  notes::routes(app, notes);
  spdlog::info("listening on port {}", port);
  app.bindaddr("127.0.0.1").port(static_cast<std::uint16_t>(port)).multithreaded().run();
  spdlog::info("stopped with {} notes", notes.all().size());
}
