// Asks GitHub's JSON API about a repository over HTTPS.
// `--self-test` asks a small server inside this program instead, so it needs no network.
#include <iostream>
#include <string>
#include <thread>

#include <httplib.h>

#include <cpr/cpr.h>
#include <curl/curl.h>
#include <nlohmann/json.hpp>

// 0: printed; 1: the server refused; 2: no answer came (no network, or TLS failed).
int show_repository(const std::string& server, const std::string& repository) {
  const cpr::Response response =
      cpr::Get(cpr::Url{server + "/repos/" + repository}, cpr::Timeout{20'000},
               cpr::Header{{"Accept", "application/vnd.github+json"}, {"User-Agent", "http-client-example"}});
  if (response.error) {
    std::cerr << "no answer: " << response.error.message << '\n';
    return 2;
  }
  if (response.status_code != 200) {
    std::cerr << "HTTP " << response.status_code << ": " << response.text << '\n';
    return 1;
  }
  const auto json = nlohmann::json::parse(response.text);
  std::cout << json.at("full_name").get<std::string>() << ": " << json.at("description").get<std::string>()
            << "\n  stars:   " << json.at("stargazers_count")
            << "\n  licence: " << json.at("license").at("spdx_id").get<std::string>() << '\n';
  return 0;
}

int self_test() {
  // A curl built without TLS would still pass the plain HTTP request below.
  const char* tls = curl_version_info(CURLVERSION_NOW)->ssl_version;
  if (tls == nullptr) {
    std::cerr << "curl was built without TLS\n";
    return 1;
  }
  std::cout << "TLS from " << std::string(tls).substr(0, std::string(tls).find('/')) << '\n';

  httplib::Server server;
  server.Get("/repos/fish/mudskipper", [](const httplib::Request&, httplib::Response& response) {
    const nlohmann::json body = {{"full_name", "fish/mudskipper"},
                                 {"description", "A fish that walks"},
                                 {"stargazers_count", 42},
                                 {"license", {{"spdx_id", "MIT"}}}};
    response.set_content(body.dump(), "application/json");
  });
  const int port = server.bind_to_any_port("127.0.0.1");
  if (port < 0) {
    std::cerr << "no free port\n";
    return 1;
  }
  std::thread serving([&server] { server.listen_after_bind(); });
  server.wait_until_ready();
  const std::string address = "http://127.0.0.1:" + std::to_string(port);
  const int found = show_repository(address, "fish/mudskipper");
  const int missing = show_repository(address, "fish/none");
  server.stop();
  serving.join();
  return found == 0 && missing == 1 ? 0 : 1;
}

int main(int argc, char** argv) {
  const std::string argument = argc == 2 ? argv[1] : "";
  if (argument == "--self-test") return self_test();
  if (argument.find('/') == std::string::npos) {
    std::cerr << "usage: http-client <owner>/<repository> | --self-test\n";
    return 64;
  }
  return show_repository("https://api.github.com", argument);
}
