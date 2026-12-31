#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

#include <feeds/feed.hpp>

TEST(Feed, ReadsRss) {
  std::ifstream in("tests/news.xml");
  const feeds::Feed feed = feeds::parse({std::istreambuf_iterator<char>(in), {}});
  EXPECT_EQ(feed.title, "Harbour news");
  ASSERT_EQ(feed.entries.size(), 2U);
  EXPECT_EQ(feed.entries[1].title, "Fog & ice until Friday");
}

TEST(Feed, ReadsAtom) {
  const feeds::Feed feed = feeds::parse(
      "<feed><title>t</title><entry><title>one</title><updated>2026-12-01</updated></entry></feed>");
  ASSERT_EQ(feed.entries.size(), 1U);
  EXPECT_EQ(feed.entries[0].date, "2026-12-01");
}

TEST(Feed, RefusesWhatIsNoFeed) {
  EXPECT_THROW(feeds::parse("<html></html>"), std::runtime_error);
  EXPECT_THROW(feeds::parse("nothing"), std::runtime_error);
}

TEST(Fetch, SaysWhatWentWrong) {
  EXPECT_THROW(feeds::fetch("http://127.0.0.1:1/"), std::runtime_error);
}
