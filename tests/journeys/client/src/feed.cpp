#include <feeds/feed.hpp>

#include <stdexcept>

#include <pugixml.hpp>

namespace feeds {

Feed parse(const std::string& xml) {
  pugi::xml_document document;
  const pugi::xml_parse_result result = document.load_string(xml.c_str());
  if (!result) throw std::runtime_error(std::string("no XML: ") + result.description());

  Feed feed;
  if (const pugi::xml_node channel = document.child("rss").child("channel")) {
    feed.title = channel.child_value("title");
    for (const pugi::xml_node item : channel.children("item")) {
      feed.entries.push_back({item.child_value("title"), item.child_value("pubDate")});
    }
  } else if (const pugi::xml_node atom = document.child("feed")) {
    feed.title = atom.child_value("title");
    for (const pugi::xml_node entry : atom.children("entry")) {
      feed.entries.push_back({entry.child_value("title"), entry.child_value("updated")});
    }
  } else {
    throw std::runtime_error("neither RSS nor Atom");
  }
  return feed;
}

}  // namespace feeds
