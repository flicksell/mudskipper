
TEST_CASE("a platform package's identity: its .pc files and those they require") {
  test::TempDir temp;
  CHECK(mud::system_package_identity("X11", temp.path).empty()); // not installed
  test::put(temp.path / "x11.pc", "Name: X11\nVersion: 1.8.7\nRequires: xproto\nLibs: -lX11\n");
  test::put(temp.path / "xproto.pc", "Name: Xproto\nVersion: 7\n");
  test::put(temp.path / "alsa.pc", "Name: alsa\nVersion: 1\n");
  const std::string first = mud::system_package_identity("X11", temp.path);
  CHECK(first.starts_with("sha256:"));
  CHECK(first.size() == 7 + 16);
  CHECK(mud::system_package_identity("x11", temp.path) == first);
  CHECK(mud::system_package_identity("Threads", temp.path).empty()); // has no .pc file
  CHECK(mud::system_package_identity("zlib", temp.path).empty());    // no platform package

  test::put(temp.path / "alsa.pc", "Name: alsa\nVersion: 2\n");
  CHECK(mud::system_package_identity("X11", temp.path) == first);
  test::put(temp.path / "xproto.pc", "Name: Xproto\nVersion: 8\n");
  CHECK(mud::system_package_identity("X11", temp.path) != first);
}
