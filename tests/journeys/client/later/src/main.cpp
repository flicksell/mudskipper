#include <exception>
#include <iostream>
#include <string>

#include <cxxopts.hpp>

#include <feeds/feed.hpp>

int main(int argc, char** argv) {
  cxxopts::Options options("feeds", "Shows what is new in a feed");
  options.add_options()
      ("url", "The address of the feed", cxxopts::value<std::string>())
      ("ca", "A file with certificates to trust", cxxopts::value<std::string>()->default_value(""))
      ("n,count", "How many entries to show", cxxopts::value<std::size_t>()->default_value("10"))
      ("h,help", "Show this text");
  options.parse_positional({"url"});
  options.positional_help("<url>");
  try {
    const auto given = options.parse(argc, argv);
    if (given.count("help") || !given.count("url")) {
      std::cout << options.help() << "\n";
      return given.count("help") ? 0 : 2;
    }
    const feeds::Feed feed =
        feeds::parse(feeds::fetch(given["url"].as<std::string>(), given["ca"].as<std::string>()));
    std::cout << feed.title << ": " << feed.entries.size() << " entries\n";
    std::size_t left = given["count"].as<std::size_t>();
    for (const feeds::Entry& entry : feed.entries) {
      if (left-- == 0) break;
      std::cout << "  " << entry.date << "  " << entry.title << "\n";
    }
  } catch (const std::exception& error) {
    std::cerr << "feeds: " << error.what() << "\n";
    return 1;
  }
}
