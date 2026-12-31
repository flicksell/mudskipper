#include <catch2/catch_test_macros.hpp>

#include <words/words.hpp>

TEST_CASE("words are counted whatever their case") {
  const auto counts = words::count("The sea, the SEA and the wind.");
  CHECK(counts.at("the") == 3);
  CHECK(counts.at("sea") == 2);
  CHECK(counts.size() == 4);
}

TEST_CASE("letters outside ASCII are letters") {
  const auto counts = words::count("Größe, GRÖSSE; Été, été. Ωμέγα");
  CHECK(counts.at("grösse") == 2);
  CHECK(counts.at("été") == 2);
  CHECK(counts.at("ωμέγα") == 1);
}

TEST_CASE("an accent of its own joins its letter") {
  CHECK(words::fold("e\xCC\x81t\xC3\xA9") == "\xC3\xA9t\xC3\xA9");
}

TEST_CASE("what is packed comes back") {
  const std::string text(10000, 'a');
  CHECK(words::pack(text).size() < 100);
  CHECK(words::unpack(words::pack(text)) == text);
}
