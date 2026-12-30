"""What a dependency's archive or repository may hold: nothing in it is written, linked or read
outside the folder it is unpacked into (store.md, "Sources", "Unpacking"). The reader itself has
unit tests (tests/unit/util/fetch_test.cpp); here each archive is a `url` dependency of a project,
on the file system and with the rights that a user of the system has."""

import hashlib
import io
import os
import sys
import tarfile
import unittest
import zipfile
from pathlib import Path

import mudtest
from mudtest import MudTestCase, contents

WINDOWS = sys.platform == "win32"
LEAF_MAIN = (
    "#include <cstdio>\n"
    '#include "basic_leaf.hpp"\n'
    'int main() { std::printf("leaf=%d\\n", basic_leaf_value()); return 0; }\n'
)
FILE, FOLDER = tarfile.REGTYPE, tarfile.DIRTYPE
LINK, HARD = tarfile.SYMTYPE, tarfile.LNKTYPE


def escaped(text):
    """Every hostile entry has this word in its name or its content."""
    return "escaped" in text


class HostileSources(MudTestCase):
    def setUp(self):
        super().setUp()
        self.registry({})
        self.victim = self.tmp / "victim"
        self.victim.mkdir()
        (self.victim / "file").write_text("precious\n", encoding="utf-8")
        self.before = contents(self.victim)
        self.count = 0
        leaf = mudtest.FIXTURES / "libs" / "basic-leaf"
        self.leaf = [(path.relative_to(leaf).as_posix(), path.read_bytes())
                     for path in sorted(leaf.rglob("*")) if path.is_file()]

    def tar(self, entries, library=True):
        """An archive of the library basic-leaf and then `entries`: (name, content), or
        (name, type, link target[, content])."""
        self.count += 1
        path = self.tmp / f"archive{self.count}.tar"
        with tarfile.open(path, "w", format=tarfile.PAX_FORMAT) as tar:
            for entry in [*(self.leaf if library else []), *entries]:
                info = tarfile.TarInfo(entry[0])
                content = entry[1]
                if len(entry) > 2:
                    info.type, info.linkname = entry[1], entry[2]
                    content = entry[3] if len(entry) > 3 else b""
                info.size = len(content)
                if len(entry) > 3:  # a link has content only when an extended header says so
                    info.pax_headers = {"size": str(len(content))}
                tar.addfile(info, io.BytesIO(content))
        return path

    def zip(self, entries):
        self.count += 1
        path = self.tmp / f"archive{self.count}.zip"
        with zipfile.ZipFile(path, "w") as archive:
            for entry in [*self.leaf, *entries]:
                info = zipfile.ZipInfo(entry[0])
                if len(entry) > 2:  # a link: its target is its content
                    info.create_system, info.external_attr = 3, 0o120777 << 16
                archive.writestr(info, entry[-1])
        return path

    def build(self, source, name="app"):
        folder = f"{name}{self.count}"
        proj = self.make_project(folder, {
            "mud.toml": f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 17\n\n'
                        f"[dependencies]\nbasic-leaf = {{ {source} }}\n",
            "src/main.cpp": LEAF_MAIN,
        })
        return self.mud("run", cwd=proj)

    def unpack(self, archive):
        sha256 = hashlib.sha256(archive.read_bytes()).hexdigest()
        return self.build(f'url = "{archive.as_uri()}", sha256 = "{sha256}"')

    def source(self):
        """The one source folder of basic-leaf that is neither half made nor a marker."""
        [folder] = [path for path in (self.home / "src").glob("basic-leaf-*")
                    if path.is_dir() and "." not in path.name]
        return folder

    def assertNothingOutside(self):
        self.assertEqual(contents(self.victim), self.before)
        self.assertEqual(os.stat(self.victim / "file").st_nlink, 1)
        src = self.home / "src"
        for path in self.tmp.rglob("*"):
            if escaped(path.name):
                self.assertTrue(path.is_relative_to(src), msg=str(path))

    def assertRefused(self, res, *said):
        self.assertExit(res, 1)
        message, _ = self.assertErrorFormat(res)
        self.assertIn("`basic-leaf`", message)
        self.assertIn("cannot unpack", message)
        for part in said:
            self.assertIn(part, message)
        self.assertNothingOutside()
        # Nothing of it is left, and nothing half made.
        self.assertEqual([path.name for path in (self.home / "src").iterdir()], [])

    def assertBuilt(self, res):
        self.assertOk(res)
        self.assertEqual(res.out, "leaf=42\n")
        self.assertNothingOutside()

    # Names --------------------------------------------------------------------------------------

    def test_no_name_leads_outside(self):
        for name in ("../escaped", "a/../../escaped", "..\\escaped", ".. /escaped", ".../escaped",
                     (self.tmp / "escaped").as_posix(), "/escaped", "\\escaped",
                     "\\\\server\\share\\escaped"):
            with self.subTest(name=name):
                self.assertRefused(self.unpack(self.tar([(name, b"x")])))
                self.assertRefused(self.unpack(self.zip([(name, b"x")])))

    def test_names_that_are_no_files_on_windows(self):
        """Devices, drives and data streams: refused on Windows, ordinary names elsewhere."""
        names = ("NUL", "con.txt", "docs/aux.h", "COM1", "lpt9.tar.gz", "NUL .txt", "prn. .",
                 "conin$/escaped", "COM\u00b9.c", "CONOUT$", "CMakeLists.txt:escaped",
                 "docs:escaped/x", "C:escaped")
        for pack in (self.tar, self.zip):
            if not WINDOWS:
                self.assertBuilt(self.unpack(pack([(name, b"escaped") for name in names])))
                mudtest.remove_tree(self.home / "src")
                continue
            for name in names:
                with self.subTest(name=name, pack=pack.__name__):
                    self.assertRefused(self.unpack(pack([(name, b"escaped")])), name.split("/")[0])

    def test_names_that_are_one_name_on_some_systems(self):
        """`README` and `readme`, `a` and `a.`: whichever of them stands, all of it is inside."""
        for entries in (
            [("README", b"one"), ("readme", b"two"), ("Docs/a", b"a"), ("docs/b", b"b")],
            [("end", b"one"), ("end.", b"two"), ("end ", b"three")],
            [("a-long-folder-name/x", b"x"), ("A-LONG~1/y", b"y")],
        ):
            for pack in (self.tar, self.zip):
                with self.subTest(first=entries[0][0], pack=pack.__name__):
                    res = self.unpack(pack(entries))
                    self.assertBuilt(res)
                    self.assertIn((self.source() / entries[0][0]).read_bytes(),
                                  [content for _, content in entries])
                    mudtest.remove_tree(self.home / "src")

    def test_a_link_and_a_folder_of_one_name(self):
        """A link whose name is another entry's folder in another case: where they are one name,
        that entry would be written through the link."""
        same_name = (self.tmp / "VICTIM").exists()
        for first, second in (("Link", "link"), ("link", "Link")):
            with self.subTest(first=first):
                res = self.unpack(self.tar([(first, LINK, "include"), (f"{second}/escaped", b"x")]))
                if same_name:
                    self.assertRefused(res, "would be written through")
                else:
                    self.assertBuilt(res)
                    mudtest.remove_tree(self.home / "src")

    # Links --------------------------------------------------------------------------------------

    def test_no_link_leads_outside(self):
        up = "../" * 12
        outside = os.path.relpath(self.victim / "file", self.tmp)
        targets = [
            "../victim/file", "../../../victim/file", (self.victim / "file").as_posix(),
            f"{up}{outside}", "/proc/self/cwd", "/proc/self/root/etc/passwd", "/proc/self/environ",
            f"{up}proc/self/environ", "/dev/stdin", "include/../../escaped",
        ]
        if WINDOWS:
            targets += [str(self.victim / "file"), "..\\escaped", "C:escaped", "C:\\Windows",
                        "\\Windows", "\\\\localhost\\c$", "\\\\?\\C:\\Windows", "\\\\.\\NUL"]
        for target in targets:
            with self.subTest(target=target):
                self.assertRefused(self.unpack(self.tar([("bad", LINK, target)])), "bad")
                self.assertRefused(self.unpack(self.tar([("bad", HARD, target)])), "bad")
                self.assertRefused(
                    self.unpack(self.tar([("bad", HARD, target, b"escaped\n")])), "bad")
                self.assertRefused(self.unpack(self.zip([("bad", LINK, target)])), "bad")

    def test_nothing_is_written_or_linked_through_a_link(self):
        for label, entries in {
            "a file through a link": [("up", LINK, "../../../victim"), ("up/escaped", b"x")],
            "over a link": [("up", LINK, "../../../victim/file"), ("up", HARD, "up", b"escaped")],
            "a hard link through a link": [("up", LINK, "../../../victim"), ("bad", HARD, "up/file")],
            "a link to a link": [("deep/a/b", LINK, "../.."), ("out", LINK, "deep/a/b/../../..")],
            "after the top folder goes": None,
        }.items():
            with self.subTest(label):
                if entries is None:
                    top = [(f"top/{name}", content) for name, content in self.leaf]
                    archive = self.tar([*top, ("top/up", LINK, "..")], library=False)
                else:
                    archive = self.tar(entries)
                res = self.unpack(archive)
                if WINDOWS and label == "a link to a link" and res.code == 0:
                    # Windows takes `..` off the text of a link before it follows any other, so
                    # there this one leads to the source folder itself.
                    self.assertBuilt(res)
                    leads = Path(os.path.realpath(self.source() / "out", strict=True))
                    self.assertTrue(leads.samefile(self.source()), msg=str(leads))
                    mudtest.remove_tree(self.home / "src")
                    continue
                self.assertRefused(res)

    @unittest.skipUnless(WINDOWS, "elsewhere these are ordinary names")
    def test_a_link_to_a_name_windows_reads_in_another_way(self):
        """`.. ` may be read as `..`, `NUL` is a device and `x:y` a data stream: refused, or a link
        that still leads inside."""
        for target in (".. /.. /.. /victim/file", "...", "include/.. /.. /escaped", "NUL",
                       "include/con", "COM1", "CMakeLists.txt:escaped", "CMakeLists.txt."):
            with self.subTest(target=target):
                res = self.unpack(self.tar([("bad", LINK, target)]))
                if res.code != 0:
                    self.assertRefused(res)
                    continue
                self.assertBuilt(res)
                link = self.source() / "bad"
                if os.path.lexists(link):
                    leads = Path(os.path.realpath(link))
                    self.assertTrue(leads.is_relative_to(self.source()), msg=str(leads))
                mudtest.remove_tree(self.home / "src")

    def test_links_that_stay_inside_are_kept(self):
        res = self.unpack(self.tar([
            ("one", LINK, "include/basic_leaf.hpp"), ("folder", LINK, "include"),
            ("deep/back", LINK, "../CMakeLists.txt"), ("copy", HARD, "CMakeLists.txt"),
        ]))
        self.assertBuilt(res)
        source = self.source()
        self.assertEqual((source / "deep" / "back").read_bytes(), (source / "CMakeLists.txt").read_bytes())
        self.assertEqual((source / "folder" / "basic_leaf.hpp").read_bytes(),
                         (source / "one").read_bytes())
        # A hard link is a file of its own: changing one changes no other.
        self.assertEqual((source / "copy").read_bytes(), (source / "CMakeLists.txt").read_bytes())
        self.assertEqual(os.stat(source / "copy").st_nlink, 1)

    def test_what_is_neither_a_file_nor_a_folder_is_refused(self):
        for kind in (tarfile.CHRTYPE, tarfile.BLKTYPE, tarfile.FIFOTYPE):
            with self.subTest(kind=kind):
                self.assertRefused(self.unpack(self.tar([("bad", kind, "")])), "bad")

    def test_links_of_a_zip_that_stay_inside_are_kept(self):
        """GitHub's zip archive of a repository with a link has one."""
        res = self.unpack(self.zip([("folder", LINK, "include"),
                                    ("deep/back", LINK, "../CMakeLists.txt")]))
        self.assertBuilt(res)
        source = self.source()
        if WINDOWS and not (source / "folder").is_symlink():
            return  # this user may make none: they are left out
        self.assertEqual((source / "deep" / "back").read_bytes(), (source / "CMakeLists.txt").read_bytes())
        self.assertEqual(os.readlink(source / "folder"), "include")

    # Long paths ---------------------------------------------------------------------------------

    LONG = "/".join(["a-folder-with-a-name-of-some-length"] * 9) + "/file.txt"

    def assertLongPath(self, res):
        if WINDOWS and not long_paths_enabled():
            self.assertExit(res, 1)
            self.assertErrorFormat(res)
            self.assertEqual([path.name for path in (self.home / "src").iterdir()], [])
            return
        self.assertBuilt(res)
        file = self.source() / self.LONG
        self.assertGreater(len(str(file)), 330)
        self.assertEqual(file.read_bytes(), b"deep\n")
        # The source is read-only to its last file, and can be fetched again.
        self.assertFalse(os.stat(file).st_mode & 0o222)

    def test_a_path_longer_than_windows_once_allowed(self):
        """Longer than 260 characters: whole where the system allows it, else an error that leaves
        nothing."""
        for pack in (self.tar, self.zip):
            with self.subTest(pack=pack.__name__):
                self.assertLongPath(self.unpack(pack([(self.LONG, b"deep\n")])))
                mudtest.remove_tree(self.home / "src")

    # Repositories -------------------------------------------------------------------------------

    def repository(self, entries, mode="100644"):
        """The library basic-leaf as a repository with `entries` put into its index as they are,
        whatever this file system would make of them. Returns the source for mud.toml."""
        self.lib_repo("basic-leaf")
        repo = self.tmp / "libs" / "basic-leaf"
        blob = self.tmp / "blob"
        for name, content, *kind in entries:
            blob.write_bytes(content)
            made = self._git(repo, "hash-object", "-w", "--no-filters", blob)
            self._git(repo, "-c", "core.protectNTFS=false", "-c", "core.protectHFS=false",
                      "update-index", "--add", "--cacheinfo", f"{kind[0] if kind else mode},{made},{name}")
        self._git(repo, "commit", "--quiet", "--message", "more")
        return f'git = "{repo.as_uri()}", rev = "{self._git(repo, "rev-parse", "HEAD")}"'

    def test_a_long_path_in_a_repository(self):
        self.assertLongPath(self.build(self.repository([(self.LONG, b"deep\n")])))

    def test_names_of_a_repository_that_are_one_name_on_some_systems(self):
        res = self.build(self.repository([("README", b"one"), ("readme", b"two"),
                                          ("Docs/a", b"a"), ("docs/b", b"b")]))
        self.assertBuilt(res)
        self.assertIn((self.source() / "README").read_bytes(), (b"one", b"two"))

    def test_names_of_a_repository_that_are_no_files_on_windows(self):
        """Git checks what it writes: such a commit is an error there, and leaves nothing."""
        names = ("docs/aux.h", "CMakeLists.txt:escaped", "folder./escaped")
        if not WINDOWS:
            self.assertBuilt(self.build(self.repository([(name, b"escaped") for name in names])))
            return
        for name in names:
            with self.subTest(name=name):
                self.tearDown()
                self.setUp()
                res = self.build(self.repository([(name, b"escaped")]))
                self.assertExit(res, 1)
                self.assertIn("`basic-leaf`", self.assertErrorFormat(res)[0])
                self.assertNothingOutside()
                self.assertEqual([path.name for path in (self.home / "src").iterdir()], [])

    def test_a_link_of_a_repository_is_a_link_or_its_text(self):
        """A text file on Windows, for every user, whoever may make links there."""
        res = self.build(self.repository([("more", b"include/basic_leaf.hpp", "120000")]))
        self.assertBuilt(res)
        more = self.source() / "more"
        self.assertEqual(more.is_symlink(), not WINDOWS)
        if WINDOWS:
            self.assertEqual(more.read_bytes(), b"include/basic_leaf.hpp")

    def test_a_submodule_is_not_fetched_through_a_link(self):
        """Not through one of the same name, nor of the same name in another case."""
        inner = self.make_project(Path("libs") / "inner", {"inner.h": "#define X 1\n"})
        self._git(inner, "init", "--quiet")
        self._git(inner, "config", "uploadpack.allowAnySHA1InWant", "true")
        self._git(inner, "add", "--all")
        self._git(inner, "commit", "--quiet", "--message", "inner")
        commit = self._git(inner, "rev-parse", "HEAD")
        source = self.repository([
            ("Third", self.victim.as_posix().encode(), "120000"),
            (".gitmodules", f'[submodule "x"]\n\tpath = third/x\n\turl = {inner.as_uri()}\n'.encode()),
        ])
        repo = self.tmp / "libs" / "basic-leaf"
        self._git(repo, "update-index", "--add", "--cacheinfo", f"160000,{commit},third/x")
        self._git(repo, "commit", "--quiet", "--message", "submodule")
        source = source.split(", rev")[0] + f', rev = "{self._git(repo, "rev-parse", "HEAD")}"'
        res = self.build(source + ', submodules = ["third/x"]')
        self.assertEqual(contents(self.victim), self.before)
        if not (self.tmp / "VICTIM").exists():
            self.assertBuilt(res)
            self.assertTrue((self.source() / "third" / "x" / "inner.h").is_file())
        elif res.code != 0:
            self.assertErrorFormat(res)


def long_paths_enabled():
    import winreg

    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SYSTEM\CurrentControlSet\Control\FileSystem") as key:
        try:
            return winreg.QueryValueEx(key, "LongPathsEnabled")[0] == 1
        except FileNotFoundError:
            return False


if __name__ == "__main__":
    unittest.main()
