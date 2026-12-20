// The pages of `mud help <topic>`: the files of docs/help/, compiled into the binary.
// Rules: docs/contracts/cli.md, `mud help`.
#include "cli/commands.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>

#include "util/embedded.hpp"

namespace mud::cli {
namespace {

constexpr std::string_view help_folder = "docs/help/";
constexpr std::string_view help_extension = ".txt";

} // namespace

std::vector<HelpTopic> help_topics() {
  std::vector<HelpTopic> topics;
  for (const std::string_view file : embedded_files(help_folder)) {
    if (!file.ends_with(help_extension)) {
      continue;
    }
    HelpTopic topic;
    topic.name = file.substr(help_folder.size(),
                             file.size() - help_folder.size() - help_extension.size());
    topic.text = *embedded_file(file);
    // The first line is "<topic>: <summary>".
    const std::string_view first = topic.text.substr(0, topic.text.find('\n'));
    const std::string_view prefix = topic.name;
    if (first.starts_with(prefix) && first.substr(prefix.size()).starts_with(": ")) {
      topic.summary = first.substr(prefix.size() + 2);
    }
    topics.push_back(topic);
  }
  return topics;
}

std::optional<std::string_view> help_page(std::string_view name) {
  for (const HelpTopic& topic : help_topics()) {
    if (topic.name == name) {
      return topic.text;
    }
  }
  return std::nullopt;
}

std::string all_help_pages() {
  std::string text;
  for (const HelpTopic& topic : help_topics()) {
    if (!text.empty()) {
      text += '\n';
    }
    text += topic.text;
  }
  return text;
}

std::string help_topic_list() {
  std::string text;
  for (const HelpTopic& topic : help_topics()) {
    std::string line = "  " + std::string(topic.name);
    line.resize(std::max<std::size_t>(line.size() + 1, 22), ' ');
    text += line + std::string(topic.summary) + "\n";
  }
  return text;
}

} // namespace mud::cli
