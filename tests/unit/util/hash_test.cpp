#include "doctest/doctest.h"

#include <string>

#include "test_support.hpp"
#include "util/hash.hpp"

// The example messages of FIPS 180-4 / the NIST SHA-256 test vectors.
TEST_CASE("sha256_hex matches the standard vectors") {
  CHECK(mud::sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(mud::sha256_hex("abc") ==
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  // 448 bits: the padding does not fit in the same block.
  CHECK(mud::sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  // 896 bits.
  CHECK(mud::sha256_hex(
            "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopq"
            "klmnopqrlmnopqrsmnopqrstnopqrstu") ==
        "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");
  CHECK(mud::sha256_hex(std::string(1000000, 'a')) ==
        "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("sha256_hex handles every padding length and bytes above 0x7f") {
  // Lengths around the 55/56 and 63/64 byte block boundaries, checked against `shasum -a 256`.
  CHECK(mud::sha256_hex(std::string(55, 'a')) ==
        "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
  CHECK(mud::sha256_hex(std::string(56, 'a')) ==
        "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a");
  CHECK(mud::sha256_hex(std::string(63, 'a')) ==
        "7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34");
  CHECK(mud::sha256_hex(std::string(64, 'a')) ==
        "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
  CHECK(mud::sha256_hex(std::string("\x00\xff\x80\x7f", 4)) ==
        "049426b578cc61154a0dffb6e0fe305e12ac496d6e36e0d833d55fffc363fa51");
}

TEST_CASE("sha256_file hashes the file's bytes") {
  test::TempDir temp;
  test::put(temp.path / "abc.txt", "abc");
  auto small = mud::sha256_file(temp.path / "abc.txt");
  REQUIRE(small.has_value());
  CHECK(*small == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

  // Larger than one read buffer.
  test::put(temp.path / "large.bin", std::string(1000000, 'a'));
  auto large = mud::sha256_file(temp.path / "large.bin");
  REQUIRE(large.has_value());
  CHECK(*large == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

  test::put(temp.path / "empty", "");
  auto empty = mud::sha256_file(temp.path / "empty");
  REQUIRE(empty.has_value());
  CHECK(*empty == mud::sha256_hex(""));
}

TEST_CASE("sha256_file fails for a missing file or a folder") {
  test::TempDir temp;
  auto missing = mud::sha256_file(temp.path / "missing.bin");
  REQUIRE_FALSE(missing.has_value());
  CHECK(missing.error().message.find((temp.path / "missing.bin").string()) != std::string::npos);

  CHECK_FALSE(mud::sha256_file(temp.path).has_value());
}
