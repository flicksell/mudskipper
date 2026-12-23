// A JSON endpoint in Drogon. `--check` serves on a free port, asks itself once and stops.
#include <cstdint>
#include <functional>
#include <iostream>
#include <string>

#include <drogon/drogon.h>

using Callback = std::function<void(const drogon::HttpResponsePtr&)>;

void greet(const drogon::HttpRequestPtr&, Callback&& answer, const std::string& name) {
  Json::Value body;
  body["greeting"] = "Hello, " + name + "!";
  body["letters"] = static_cast<Json::UInt64>(name.size());
  answer(drogon::HttpResponse::newHttpJsonResponse(body));
}

int main(int argc, char** argv) {
  const bool check = argc == 2 && std::string(argv[1]) == "--check";
  int result = check ? 1 : 0;

  drogon::app().setLogLevel(trantor::Logger::kWarn);
  drogon::app().registerHandler("/greet/{name}", &greet, {drogon::Get});
  drogon::app().addListener("127.0.0.1", check ? 0 : 8080);  // 0: the system chooses a port

  if (check) {
    // Runs once the server listens, so the port is known.
    drogon::app().registerBeginningAdvice([&result] {
      const std::uint16_t port = drogon::app().getListeners().front().toPort();
      auto client = drogon::HttpClient::newHttpClient("http://127.0.0.1:" + std::to_string(port));
      auto request = drogon::HttpRequest::newHttpRequest();
      request->setPath("/greet/mud");
      client->sendRequest(
          request,
          [&result, client](drogon::ReqResult sent, const drogon::HttpResponsePtr& response) {
            if (sent == drogon::ReqResult::Ok && response->getJsonObject()) {
              const Json::Value& body = *response->getJsonObject();
              std::cout << "GET /greet/mud  " << response->getStatusCode() << ' ' << body["greeting"].asString()
                        << " (" << body["letters"].asInt() << " letters)\n";
              result = body["letters"].asInt() == 3 ? 0 : 1;
            }
            drogon::app().quit();
          },
          10.0);
    });
  } else {
    std::cout << "Serving http://127.0.0.1:8080/greet/you (Ctrl+C stops it)" << std::endl;
  }
  drogon::app().run();
  return result;
}
