// The rules between the packages of a workspace. Rules: docs/contracts/workspace.md.
#include <string>
#include <vector>

#include "helpers.hpp"

namespace {

// Members `a` and `b`, with the files of each.
mud::Result<void> checked(const model_test::Strings& a, const model_test::Strings& b,
                          const model_test::Strings& a_uses = {}) {
  mud::Workspace workspace;
  std::vector<mud::Package> packages;
  for (const auto& [name, files] : {std::pair{"a", a}, std::pair{"b", b}}) {
    mud::Member member;
    member.dir = name;
    member.manifest = model_test::manifest();
    member.manifest.name = name;
    packages.push_back(model_test::resolve_ok(member.manifest, files));
    workspace.members.push_back(member);
  }
  workspace.members[0].uses = a_uses;
  return mud::check_members(workspace, packages);
}

std::string error(const mud::Result<void>& result) {
  REQUIRE_FALSE(result.has_value());
  CHECK(result.error().exit_code == mud::exit_usage);
  return result.error().message;
}

} // namespace

TEST_CASE("workspace: targets of different kinds may share a name, those of one kind may not") {
  CHECK(checked({"src/main.cpp", "src/x.cpp"}, {"src/bin/c.cpp", "tests/a.cpp"}).has_value());
  CHECK(error(checked({"src/main.cpp"}, {"src/bin/a.cpp"})) ==
        "members `a` and `b` have targets of the same name: executable `a` and executable `a`");
  CHECK(error(checked({"tests/basic.cpp"}, {"tests/basic.cpp"})) ==
        "members `a` and `b` have targets of the same name: test `basic` and test `basic`");
  // One file on a disk that ignores case, and the program of a test.
  CHECK_FALSE(checked({"src/bin/Tool.cpp"}, {"src/bin/tool.cpp"}).has_value());
  CHECK_FALSE(checked({"tests/x.cpp"}, {"src/bin/test_x.cpp"}).has_value());
}

TEST_CASE("workspace: only a member with a library can be used by another") {
  CHECK(checked({"src/main.cpp"}, {"src/b.cpp"}, {"b"}).has_value());
  CHECK(error(checked({"src/main.cpp"}, {"src/main.cpp"}, {"b"})) ==
        "`a` depends on `b`, a member without a library");
}
