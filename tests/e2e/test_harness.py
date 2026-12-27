"""Tests of the harness itself: the fixture-library helpers of mudtest.py, and the fixture
libraries built with plain CMake. See docs/contracts/testing.md."""

import hashlib
import subprocess
import sys
import tarfile
import time
from unittest import mock

import mudtest
from mudtest import FIXTURES, MudTestCase

try:
    import tomllib
except ImportError:  # before Python 3.11
    tomllib = None


def files_of(root):
    """Every file under root except the repository data, as {relative path: bytes}."""
    return {
        path.relative_to(root).as_posix(): path.read_bytes()
        for path in root.rglob("*")
        if path.is_file() and ".git" not in path.relative_to(root).parts
    }


class CorpusRunnerTest(MudTestCase):
    def test_what_an_entry_installs_leaves_out_folders_named_for_another_library(self):
        sys.path.insert(0, str(mudtest.REPO / "index" / "tools"))
        import corpus

        # As trompeloeil installs an adapter for each test framework, and a folder of its own.
        prefix = self.make_project("entry", {
            "include/mocks.hpp": "", "include/mocks/mock.hpp": "", "include/mocks/mocks.hpp": "",
            "include/criterion/mocks.hpp": "", "include/detail/mocks.hpp": "",
            "include/detail/other.hpp": "", "lib/pkgconfig/mocks.pc": "",
        })
        self.assertEqual(corpus.installed_names(prefix, {"name": "mocks"}),
                         {"pc": ["mocks"], "include": ["detail", "mocks", "mocks.hpp"]})


class LibRepoTest(MudTestCase):
    def remote_refs(self, url):
        """What `git ls-remote` reports for a URL, as {ref: commit}."""
        lines = self._git(self.tmp, "ls-remote", url).splitlines()
        return {ref: commit for commit, ref in (line.split("\t") for line in lines)}

    def test_lib_repo_is_a_repository_with_one_commit_a_tag_and_a_branch(self):
        url, commit = self.lib_repo("alpha")

        repo = self.tmp / "libs" / "alpha"
        self.assertEqual(url, repo.as_uri())
        self.assertTrue(url.startswith("file:///"), msg=url)
        self.assertRegex(commit, r"^[0-9a-f]{40}$")
        self.assertEqual(files_of(repo), files_of(FIXTURES / "libs" / "alpha"))

        self.assertEqual(
            self.remote_refs(url),
            {"HEAD": commit, "refs/heads/main": commit, "refs/tags/v1": commit},
        )
        self.assertEqual(self._git(repo, "rev-list", "--count", "HEAD"), "1")
        self.assertEqual(self._git(repo, "status", "--porcelain"), "")

        # A clone by URL holds the fixture's files.
        clone = self.tmp / "clone"
        self._git(self.tmp, "clone", "--quiet", "--branch", "v1", url, clone)
        self.assertEqual(files_of(clone), files_of(FIXTURES / "libs" / "alpha"))

    def test_lib_repo_takes_the_names_of_the_tag_and_the_branch(self):
        url, commit = self.lib_repo("alpha", tag="1.2.3", branch="trunk")
        self.assertEqual(
            self.remote_refs(url),
            {"HEAD": commit, "refs/heads/trunk": commit, "refs/tags/1.2.3": commit},
        )

    def test_each_library_has_its_own_repository(self):
        alpha_url, alpha_commit = self.lib_repo("alpha")
        beta_url, beta_commit = self.lib_repo("beta")
        self.assertNotEqual(alpha_url, beta_url)
        self.assertNotEqual(alpha_commit, beta_commit)
        self.assertEqual(self.remote_refs(beta_url)["refs/tags/v1"], beta_commit)

    def test_lib_commit_moves_the_branch_and_leaves_the_tag(self):
        url, first = self.lib_repo("alpha")
        second = self.lib_commit("alpha", {"src/alpha.c": "int alpha_value(void) { return 12; }\n"})
        self.assertRegex(second, r"^[0-9a-f]{40}$")
        self.assertNotEqual(second, first)
        self.assertEqual(
            self.remote_refs(url),
            {"HEAD": second, "refs/heads/main": second, "refs/tags/v1": first},
        )

        repo = self.tmp / "libs" / "alpha"
        self.assertEqual(self._git(repo, "rev-parse", "HEAD^"), first)
        self.assertEqual(
            self._git(repo, "show", "HEAD:src/alpha.c"), "int alpha_value(void) { return 12; }"
        )

        # New files in new folders are committed too, and a commit needs no change at all.
        third = self.lib_commit("alpha", {"docs/notes/new.txt": "new\n"})
        self.assertEqual(self._git(repo, "show", "HEAD:docs/notes/new.txt"), "new")
        fourth = self.lib_commit("alpha", {})
        self.assertEqual(len({first, second, third, fourth}), 4)
        self.assertEqual(self.remote_refs(url)["refs/heads/main"], fourth)
        self.assertEqual(self._git(repo, "status", "--porcelain"), "")

    def test_any_commit_can_be_fetched_by_its_hash(self):
        url, first = self.lib_repo("alpha")
        second = self.lib_commit("alpha", {"extra.txt": "extra\n"})
        third = self.lib_commit("alpha", {})

        # The second commit is no branch's tip and has no tag.
        for protocol in ("0", "2"):
            for commit in (first, second, third):
                with self.subTest(protocol=protocol, commit=commit):
                    into = self.tmp / f"fetch-{protocol}-{commit}"
                    into.mkdir()
                    self._git(into, "init", "--quiet")
                    self._git(
                        into, "-c", f"protocol.version={protocol}",
                        "fetch", "--quiet", "--depth", "1", url, commit,
                    )
                    self.assertEqual(self._git(into, "rev-parse", "FETCH_HEAD"), commit)

    def test_git_ignores_the_settings_of_whoever_runs_the_tests(self):
        home = self.tmp / "user-home"
        home.mkdir()
        (home / ".gitconfig").write_text(
            "[user]\n\tname = Someone Else\n\temail = someone@example.com\n"
            "[commit]\n\tgpgsign = true\n[core]\n\tautocrlf = true\n",
            encoding="utf-8",
        )
        variables = {"HOME": str(home), "GIT_DIR": str(self.tmp / "elsewhere.git")}
        with mock.patch.dict("os.environ", variables):
            self.lib_repo("alpha")
        repo = self.tmp / "libs" / "alpha"
        self.assertEqual(
            self._git(repo, "log", "-1", "--format=%an <%ae>"), "mud tests <tests@mud.invalid>"
        )
        self.assertFalse((self.tmp / "elsewhere.git").exists())


class LibsPlaceholderTest(MudTestCase):
    def setUp(self):
        super().setUp()
        # A fixture library made for this test: one file names two other repositories.
        self.fixtures = self.tmp / "fixtures"
        lib = self.fixtures / "libs" / "linked"
        (lib / "cmake").mkdir(parents=True)
        (lib / "CMakeLists.txt").write_bytes(
            b'set(ALPHA "@LIBS@/alpha")\r\nset(BETA "@LIBS@/beta.git")\n'
        )
        (lib / "cmake" / "plain.cmake").write_bytes(b"# nothing to replace @ LIBS @\n")
        (lib / "data.bin").write_bytes(b"\x00\xff@LIBS@\x00")
        self.libs = (self.tmp / "libs").as_uri()
        self.replaced = {
            "CMakeLists.txt": (
                f'set(ALPHA "{self.libs}/alpha")\r\nset(BETA "{self.libs}/beta.git")\n'.encode()
            ),
            "cmake/plain.cmake": b"# nothing to replace @ LIBS @\n",
            "data.bin": b"\x00\xff@LIBS@\x00",  # not a text file: left as it is
        }

    def test_lib_repo_replaces_the_placeholder_in_text_files(self):
        with mock.patch.object(mudtest, "FIXTURES", self.fixtures):
            url, commit = self.lib_repo("linked")
        self.assertEqual(url, f"{self.libs}/linked")
        repo = self.tmp / "libs" / "linked"
        self.assertEqual(files_of(repo), self.replaced)
        # It is the replaced text that was committed.
        self.assertEqual(self._git(repo, "status", "--porcelain"), "")
        self.assertIn(f'"{self.libs}/alpha"', self._git(repo, "show", f"{commit}:CMakeLists.txt"))

    def test_lib_archive_replaces_the_placeholder_in_text_files(self):
        with mock.patch.object(mudtest, "FIXTURES", self.fixtures):
            url, _ = self.lib_archive("linked")
        self.assertEqual(url, (self.tmp / "archives" / "linked.tar.gz").as_uri())
        with tarfile.open(self.tmp / "archives" / "linked.tar.gz") as tar:
            content = {
                member.name: tar.extractfile(member).read() for member in tar if member.isfile()
            }
        self.assertEqual(content, {f"linked/{name}": data for name, data in self.replaced.items()})


class LibArchiveTest(MudTestCase):
    def test_lib_archive_packs_the_fixture_under_one_folder(self):
        url, sha256 = self.lib_archive("alpha")

        archive = self.tmp / "archives" / "alpha.tar.gz"
        self.assertEqual(url, archive.as_uri())
        self.assertRegex(sha256, r"^[0-9a-f]{64}$")
        self.assertEqual(sha256, hashlib.sha256(archive.read_bytes()).hexdigest())
        # Nothing but the archive is left beside it.
        self.assertEqual([path.name for path in archive.parent.iterdir()], ["alpha.tar.gz"])

        # The system tar unpacks it, as mud does, into the single folder `alpha`.
        unpacked = self.tmp / "unpacked"
        unpacked.mkdir()
        subprocess.run(["tar", "-xzf", str(archive), "-C", str(unpacked)], check=True)
        self.assertEqual([path.name for path in unpacked.iterdir()], ["alpha"])
        self.assertEqual(files_of(unpacked / "alpha"), files_of(FIXTURES / "libs" / "alpha"))

    def test_archives_and_repositories_do_not_get_in_each_others_way(self):
        self.lib_repo("alpha")
        alpha_url, _ = self.lib_archive("alpha")
        beta_url, _ = self.lib_archive("beta")
        self.assertNotEqual(alpha_url, beta_url)
        self.assertEqual(
            sorted(path.name for path in (self.tmp / "archives").iterdir()),
            ["alpha.tar.gz", "beta.tar.gz"],
        )


class RegistryTest(MudTestCase):
    COMMIT = "cd952f49f95bb27154ae77dbb103032d95f6e580"

    def test_env_names_no_registry_until_one_is_written(self):
        with mock.patch.dict("os.environ", {"MUD_REGISTRY": "/somewhere/else"}):
            self.assertNotIn("MUD_REGISTRY", self.env())
            folder = self.registry({})
            self.assertEqual(self.env()["MUD_REGISTRY"], str(folder))
        self.assertEqual(folder, self.tmp / "registry")
        self.assertEqual(list(folder.iterdir()), [])
        self.assertEqual(self.env()["MUD_REGISTRY"], str(folder))

    def test_registry_writes_a_folder_per_library(self):
        entries = {
            "libpng": {
                "version": "1.6.59",
                "git": "https://github.com/pnggroup/libpng",
                "tag": "v1.6.59",
                "rev": self.COMMIT,
                "repositories": ["https://github.com/glennrp/libpng"],
                "find": ["PNG"],
                "module-only": [],
                "options": {
                    "PNG_SHARED": False,
                    "PNG_TESTS": True,
                    "PNG_LEVEL": 3,
                    "A.B": "x y",
                },
                "subdir": "",
                "aliases": {"png": "PNG::PNG"},
                "find-variables": {},
                "vendor": {"imgui": {"git": "https://example.com/imgui", "rev": self.COMMIT}},
            },
            "zlib": {
                "version": "1.3.2",
                "url": "file:///tmp/z \"q\" \\ é.tar.gz",
                "sha256": "0" * 64,
            },
        }
        folder = self.registry(entries)

        libraries = folder / "libraries"
        self.assertEqual(sorted(path.name for path in libraries.iterdir()), ["libpng", "zlib"])
        self.assertEqual(
            (libraries / "libpng" / "library.toml").read_text(encoding="utf-8"),
            'name = "libpng"\n'
            'git = "https://github.com/pnggroup/libpng"\n'
            'repositories = ["https://github.com/glennrp/libpng"]\n'
            'find = ["PNG"]\n'
            "module-only = []\n"
            'options = { PNG_SHARED = false, PNG_TESTS = true, PNG_LEVEL = 3, "A.B" = "x y" }\n'
            'subdir = ""\n'
            'aliases = { png = "PNG::PNG" }\n'
            "find-variables = {}\n"
            'vendor = { imgui = { git = "https://example.com/imgui", '
            f'rev = "{self.COMMIT}" }} }}\n',
        )
        self.assertEqual(
            (libraries / "libpng" / "versions" / "1.6.59" / "source.toml").read_text(encoding="utf-8"),
            f'version = "1.6.59"\ntag = "v1.6.59"\nrev = "{self.COMMIT}"\n',
        )
        self.assertEqual(
            (libraries / "zlib" / "versions" / "1.3.2" / "source.toml").read_text(encoding="utf-8"),
            'version = "1.3.2"\n'
            'url = "file:///tmp/z \\"q\\" \\\\ é.tar.gz"\n'
            f'sha256 = "{"0" * 64}"\n',
        )
        # The index's own reader gives back what was given.
        read = mudtest.read_entries(folder)
        self.assertEqual({name: versions for name, versions in read.items()},
                         {name: [{"name": name, **entry}] for name, entry in entries.items()})

    def test_registry_writes_the_versions_of_a_library(self):
        folder = self.registry({"zlib": [
            {"version": "1.2", "git": "u", "rev": self.COMMIT, "find": ["ZLIB"]},
            {"version": "1.3", "git": "u", "rev": self.COMMIT, "find": ["ZLIB"], "targets": ["z::z"],
             "patches": {"a.patch": "one\r\n"}},
        ]})
        library = folder / "libraries" / "zlib"
        self.assertEqual((library / "library.toml").read_text(), 'name = "zlib"\ngit = "u"\nfind = ["ZLIB"]\n')
        self.assertEqual((library / "versions" / "1.3" / "source.toml").read_text(),
                         f'version = "1.3"\nrev = "{self.COMMIT}"\ntargets = ["z::z"]\n')
        self.assertEqual((library / "versions" / "1.3" / "patches" / "a.patch").read_bytes(), b"one\r\n")
        self.assertIn('[patches]\n"a.patch" = "', self.registry_text("zlib"))

    def test_an_entry_may_give_its_own_name(self):
        folder = self.registry({"zlib": {"name": "other", "version": "1"}})
        self.assertEqual(
            (folder / "libraries" / "zlib" / "library.toml").read_text(encoding="utf-8"), 'name = "other"\n'
        )

    def test_a_later_call_replaces_the_index(self):
        folder = self.registry({"alpha": {"version": "1"}, "beta": {"version": "1"}})
        self.assertEqual(self.registry({"beta": {"version": "2"}}), folder)
        self.assertEqual([path.name for path in (folder / "libraries").iterdir()], ["beta"])
        self.assertEqual([path.name for path in (folder / "libraries" / "beta" / "versions").iterdir()], ["2"])

    def test_a_value_toml_cannot_hold_is_refused(self):
        with self.assertRaises(TypeError):
            self.registry({"alpha": {"version": 1.5}})
        with self.assertRaises(TypeError):
            self.registry({"alpha": {"find": [None]}})


class EntriesTest(MudTestCase):
    def test_entries_are_the_complete_store_folders_of_one_package(self):
        self.assertEqual(self.entries("alpha"), [])  # no store folder yet

        store = self.home / "store"
        metas = {
            "alpha-ffffffffffffffff": '{"name": "alpha", "key": "ffff", "deps": {}}',
            "alpha-0123456789abcdef": '{"name": "alpha", "key": "0123", "deps": {"zlib": "9"}}',
            "alpha-extra-0123456789abcdef": '{"name": "alpha-extra"}',
            "alpha-0123456789abcdef.tmp-4242": '{"name": "alpha"}',  # a staging folder
            "alpha-ABCDEF0123456789": '{"name": "alpha"}',  # not a key
            "alpha-0123456789abcde": '{"name": "alpha"}',  # too short
            "beta-0123456789abcdef": '{"name": "beta"}',
            "libstdc++-0123456789abcdef": '{"name": "libstdc++"}',
            "libstdcxx-0123456789abcdef": '{"name": "libstdcxx"}',
        }
        for folder, meta in metas.items():
            (store / folder).mkdir(parents=True)
            (store / folder / ".mud-meta.json").write_text(meta, encoding="utf-8")
        (store / "alpha-aaaaaaaaaaaaaaaa" / "lib").mkdir(parents=True)  # no metadata: no entry

        found = self.entries("alpha")
        self.assertEqual(
            [entry.path for entry in found],
            [store / "alpha-0123456789abcdef", store / "alpha-ffffffffffffffff"],
        )
        self.assertEqual(
            [entry.meta for entry in found],
            [
                {"name": "alpha", "key": "0123", "deps": {"zlib": "9"}},
                {"name": "alpha", "key": "ffff", "deps": {}},
            ],
        )
        for name in ("alpha-extra", "libstdc++"):
            self.assertEqual([entry.meta["name"] for entry in self.entries(name)], [name])
        self.assertEqual(self.entries("gamma"), [])
        self.assertEqual(self.entries("alph"), [])


class ArchiveTest(MudTestCase):
    def test_an_archive_packed_again_later_is_the_same(self):
        first = self.lib_archive("basic-leaf")
        time.sleep(1.1)  # an archive holds times in seconds
        self.assertEqual(self.lib_archive("basic-leaf"), first)


class FixtureLibrariesTest(MudTestCase):
    """alpha and beta are real CMake projects. Until mud builds dependencies, this is the
    only thing that builds them."""

    def setUp(self):
        super().setUp()
        self.cmake = self.env().get("MUD_CMAKE")
        self.ninja = self.env().get("MUD_NINJA")
        if not (self.cmake and self.ninja):
            self.skipTest("needs cmake and ninja on the machine")

    def run_tool(self, *command):
        result = subprocess.run(list(map(str, command)), capture_output=True, text=True)
        return mudtest.Completed(result.returncode, result.stdout, result.stderr)

    def configure(self, source, *prefixes):
        """Configures source in its own build folder, with the prefixes as CMAKE_PREFIX_PATH."""
        return self.run_tool(
            self.cmake, "-S", source, "-B", self.tmp / "build" / source.name,
            "-G", "Ninja", f"-DCMAKE_MAKE_PROGRAM={self.ninja}", "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_PREFIX_PATH=" + ";".join(map(str, prefixes)),
        )

    def build_and_install(self, source):
        """Builds what configure() configured and installs it. Returns the install prefix."""
        build = self.tmp / "build" / source.name
        prefix = self.tmp / "prefix" / source.name
        self.assertOk(self.run_tool(self.cmake, "--build", build))
        self.assertOk(self.run_tool(self.cmake, "--install", build, "--prefix", prefix))
        return prefix

    def test_they_build_install_and_the_second_finds_the_first(self):
        self.lib_repo("alpha")
        self.lib_repo("beta")
        alpha = self.tmp / "libs" / "alpha"
        beta = self.tmp / "libs" / "beta"

        self.assertOk(self.configure(alpha))
        alpha_prefix = self.build_and_install(alpha)
        self.assertTrue((alpha_prefix / "include" / "alpha" / "alpha.h").is_file())
        for installed in ("cmake/alpha/alphaConfig.cmake", "cmake/alpha/alphaConfigVersion.cmake",
                          "alpha.lib" if sys.platform == "win32" else "libalpha.a"):
            self.assertEqual(len(list(alpha_prefix.glob(f"lib*/{installed}"))), 1, msg=installed)

        # beta requires alpha: without alpha's prefix its configure fails, with it it works.
        without = self.configure(beta)
        self.assertFailed(without)
        self.assertIn("alpha", without.err)
        self.assertOk(self.configure(beta, alpha_prefix))
        beta_prefix = self.build_and_install(beta)
        self.assertTrue((beta_prefix / "include" / "beta" / "beta.h").is_file())
        for installed in ("cmake/beta/betaConfig.cmake", "cmake/beta/betaTargets.cmake",
                          "beta.lib" if sys.platform == "win32" else "libbeta.a"):
            self.assertEqual(len(list(beta_prefix.glob(f"lib*/{installed}"))), 1, msg=installed)

        # A C++ program that asks for beta alone gets alpha with it, each from its own prefix,
        # and prints the values the two libraries are known by.
        consumer = self.make_project(
            "consumer",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.20)\n"
                    "project(consumer LANGUAGES CXX)\n"
                    "find_package(beta 1.0 CONFIG REQUIRED)\n"
                    "add_executable(consumer main.cpp)\n"
                    "target_link_libraries(consumer PRIVATE beta::beta)\n"
                ),
                "main.cpp": (
                    "#include <alpha/alpha.h>\n"
                    "#include <beta/beta.h>\n"
                    "#include <cstdio>\n"
                    'int main() { std::printf("%d %d\\n", alpha_value(), beta_value()); }\n'
                ),
            },
        )
        self.assertFailed(self.configure(consumer, beta_prefix))  # beta's config needs alpha
        self.assertOk(self.configure(consumer, alpha_prefix, beta_prefix))
        self.assertOk(self.run_tool(self.cmake, "--build", self.tmp / "build" / "consumer"))
        ran = self.run_tool(self.tmp / "build" / "consumer" / "consumer")
        self.assertOk(ran)
        self.assertEqual(ran.out, "11 111\n")

        # A version the installed alpha does not satisfy is refused by its version file.
        self.lib_commit(
            "beta",
            {
                "CMakeLists.txt": (beta / "CMakeLists.txt")
                .read_text(encoding="utf-8")
                .replace("find_package(alpha 1.0 ", "find_package(alpha 2.0 ")
            },
        )
        self.assertFailed(self.configure(beta, alpha_prefix))
