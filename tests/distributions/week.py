#!/usr/bin/env python3
"""What a week of use brings, in containers: the steps that run.py and later.py leave out.

    tests/distributions/week.py --dist <folder> --out <folder> <part>...

Each part is a machine of its own: upgrading from 0.1.0 and back, editors, debuggers and the
housekeeping of the store; networks that stand in the way (proxies, replaced certificates, none at
all, servers that refuse); several people on one machine and folders of another user; images,
cache mounts and sessions without a terminal. run.py holds how a machine is driven."""

import dataclasses
import pathlib
import sys

import run
from run import FMT, Machine, System

APT = "apt-get update -qq; DEBIAN_FRONTEND=noninteractive apt-get -y -qq install "
DEBIAN = APT + "build-essential git curl > /dev/null"
WORKS = r"(Building|Configuring|Fetching) "


@dataclasses.dataclass
class Part(System):
    setup: str = DEBIAN


PARTS = {
    "upgrade": Part("ubuntu:24.04", "", ""),
    "upgrade-fedora": Part("fedora:latest", "", "", setup="dnf -y -q install gcc-c++ git > /dev/null"),
    "house": Part("debian:stable", "", ""),
    "network": Part("debian:stable", "", "", setup=APT + "build-essential git curl python3 openssl > /dev/null"),
    "people": Part("ubuntu:24.04", "", ""),
    "images": Part("ubuntu:24.04", "", ""),
}

ZLIB_MAIN = '#include <zlib.h>\n#include <stdio.h>\nint main(void) { printf("header %s library %s\\n", ZLIB_VERSION, zlibVersion()); }\n'
BETA = """cmake_minimum_required(VERSION 3.20)
project(beta C)
find_package(ZLIB REQUIRED)
find_package(SQLite3)
add_executable(beta main.c)
target_link_libraries(beta PRIVATE ZLIB::ZLIB)
if(SQLite3_FOUND)
  target_link_libraries(beta PRIVATE SQLite::SQLite3)
endif()
enable_testing()
add_test(NAME beta COMMAND beta)
"""
PC = """cmake_minimum_required(VERSION 3.20)
project(pc C)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Z REQUIRED zlib)
add_executable(pc main.c)
target_include_directories(pc PRIVATE ${Z_INCLUDE_DIRS})
target_link_directories(pc PRIVATE ${Z_LIBRARY_DIRS})
target_link_libraries(pc PRIVATE ${Z_LIBRARIES})
"""
# A library that asks pkg-config for zlib, and says which header it was compiled with.
PCLIB = """cmake_minimum_required(VERSION 3.20)
project(pclib C)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Z REQUIRED zlib)
add_library(pclib p.c)
target_include_directories(pclib PRIVATE ${Z_INCLUDE_DIRS})
target_link_libraries(pclib PUBLIC ${Z_LINK_LIBRARIES})
install(TARGETS pclib EXPORT p)
install(EXPORT p FILE pclibConfig.cmake NAMESPACE pclib:: DESTINATION lib/cmake/pclib)
"""


def put(path, text):
    return f"mkdir -p \"$(dirname '{path}')\" && cat > '{path}' <<'END'\n{text}END\n"


class Week(Machine):
    def play(self):
        code, out = self.docker("run", "-d", "--name", self.box, "--cap-add", "SYS_PTRACE", "--shm-size", "1g",
                                "-v", f"{run.REPO}:/work:ro", "-v", f"{self.dist}:/dist:ro", self.system.image, "sleep", "7200")
        if code:
            self.note("start the container", False, out.strip()[-200:])
            return
        self.run("mkdir -p /home/user && chown 1000:1000 /home/user", root=True)
        if not self.step("a compiler, git and curl", self.system.setup, root=True)[0]:
            return
        self.run("c++ --version | head -1; git --version; curl --version | head -1", root=True)
        getattr(self, self.name.split("-")[0])()

    def install(self, old=False):
        where = "https://github.com/flicksell/mudskipper/releases/download/v0.1.0" if old else "file:///dist"
        self.step("install 0.1.0" if old else "install mud", "curl -fsSL file:///work/install.sh | sh", "installed mud",
                  env={"MUD_DOWNLOAD_URL": where})

    def of(self, uid, name, script, holds="", lacks=None, code=0, home=None, **env):
        """A step of the user `uid`, who has the mud of the user the machine is for."""
        # By name where there is one: with numbers alone Docker leaves out the user's other groups.
        args = ["exec", "-u", f"u{uid}" if uid in (1001, 1002) else f"{uid}:{uid}", "-e", "NO_COLOR=1", "-e", f"HOME={home or f'/home/u{uid}'}"]
        for key, value in env.items():
            args += ["-e", f"{key}={value}"]
        got, out = self.docker(*args, self.box, "sh", "-c", "PATH=$PATH:/home/user/.local/bin; " + script)
        self.write(f"\n=== {name}\n[{uid}]$ {script}\n{out}[exit {got}]\n")
        wrong = "" if (got != 0) == (code != 0) else f"exit {got}"
        if not wrong and not run.re.search(holds, out):
            wrong = f"no `{holds}` in the output"
        if not wrong and lacks and run.re.search(lacks, out):
            wrong = f"`{run.re.search(lacks, out)[0]}` in the output"
        self.note(name, not wrong, wrong)
        return not wrong, out

    # --- 1 and 2: upgrading, editors, debuggers ----------------------------------------------

    def upgrade(self):
        fedora = self.name == "upgrade-fedora"
        self.run("dnf -y -q install zlib-devel sqlite-devel pkgconf-pkg-config gdb clang-tools-extra > /dev/null" if fedora else
                 APT + "zlib1g-dev libsqlite3-dev pkg-config gdb clangd > /dev/null", root=True)
        self.install(old=True)
        self.step("0.1.0: a new project", "mud new alpha && cd alpha && mud add fmt && mud add doctest --dev\n" + put("src/main.cpp", FMT) +
                  put("tests/one.cpp", "#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN\n#include <doctest/doctest.h>\n"
                                       "TEST_CASE(\"one\") { CHECK(1 == 1); }\n") + "mud run && mud test", r"fmt \d+")
        self.step("0.1.0: an existing project", put("beta/CMakeLists.txt", BETA) + put("beta/main.c", ZLIB_MAIN) +
                  "cd beta && mud build && mud add zlib && mud run && mud status", "header 1.4 library 1.4")
        self.run("cp ~/.local/bin/mud ~/mud010")
        self.install()
        for name, holds in (("alpha", r"fmt \d+"), ("beta", "header 1.4 library 1.4")):
            here = {"cwd": f"/home/user/{name}"}
            self.step(f"{name}: status before a build", "mud status", "mud store", **here)
            self.step(f"{name}: run", "mud run", holds, **here)
            self.step(f"{name}: again", "mud run", holds, WORKS, **here)
            self.step(f"{name}: a day", "mud test && mud build --release && mud update && mud tree && mud status && mud doctor && "
                      "git init -q . 2>/dev/null; mud run", holds, **here)
        self.step("beta: move sqlite3 too", "mud add sqlite3 && mud run && mud status", "header 1.4", "also takes it|pkg-config",
                  cwd="/home/user/beta")
        self.step("beta: and back", "mud remove sqlite3 && mud run", "header 1.4", cwd="/home/user/beta")
        self.step("0.1.0 again, same folder", "cd alpha && ~/mud010 run && ~/mud010 test", r"fmt \d+")
        self.step("0.1.1 after it", "cd alpha && mud run", r"fmt \d+")
        colleague = {"MUD_HOME": "/home/user/colleague"}
        self.step("a new project of 0.1.1", "mud new gamma && cd gamma && mud add fmt@11.2.0 zlib\n" + put("src/main.cpp", FMT) + "mud run", "fmt 1102")
        self.step("a colleague with 0.1.0", "cd gamma && ~/mud010 run && ~/mud010 status", "fmt 1102", env=colleague)
        self.step("compile_commands.json", "cd alpha && rm -rf .mud compile_commands.json && mud build && ls compile_commands.json && "
                  "mud add nlohmann-json && mud build && grep -c nlohmann compile_commands.json && mud build --release && "
                  "grep -c build/release compile_commands.json", "2")
        self.step("clangd", "cd alpha && mud build && clangd --check=src/main.cpp 2>&1 | grep -E 'E\\[|errors|CDB'", " 0 errors")
        self.step("clangd in a library's header", "cd alpha && H=$(echo ~/.mud/store/fmt-*/include/fmt/format.h | cut -d' ' -f1) && "
                  "clangd --check=$H 2>&1 | grep -E 'E\\[|errors|CDB|fallback|infer' | head -5")
        self.step("gdb: the program", "cd alpha && gdb -batch -ex 'break main.cpp:2' -ex run -ex bt -ex 'info source' .mud/build/dev/bin/alpha 2>&1",
                  r"main\.cpp:2")
        self.step("gdb: into a library", "cd alpha && gdb -batch -ex 'break fmt::v12::vprint' -ex run -ex step -ex bt .mud/build/dev/bin/alpha 2>&1", "vprint")
        self.step("debug-dependencies", "cd alpha && printf '\\n[build]\\ndebug-dependencies = true\\n' >> mud.toml && mud build && "
                  "gdb -batch -ex 'break fmt::v12::vprint' -ex run -ex bt -ex step -ex list .mud/build/dev/bin/alpha 2>&1", r"fmt/(format|base)[\w-]*\.h:|format\.cc:")

    # --- 6: housekeeping ---------------------------------------------------------------------

    def house(self):
        self.run(APT + "zlib1g-dev pkg-config > /dev/null", root=True)
        self.install()
        self.step("two projects", "mud new alpha && cd alpha && mud add fmt zlib\n" + put("src/main.cpp", FMT) + "mud run && cd .. && " +
                  put("pc/CMakeLists.txt", PC) + put("pc/main.c", ZLIB_MAIN) + "cd pc && mud add zlib && mud run", "header 1.4 library 1.4")
        entry = "s/^fmt.*/fmt = { version = \"12.2.1\", options = { BUILD_SHARED_LIBS = true } }/"
        self.step("a shared library", "cp -R alpha sharer && cd sharer && rm -rf .mud && sed -i '" + entry + "' mud.toml && mud run", r"fmt \d+")
        self.step("what takes the space", "mud doctor | grep home; du -sh ~/.mud ~/.mud/*", "store")
        self.run("mkdir -p /big && chown 1000:1000 /big", root=True)
        moved = {"MUD_HOME": "/big/mud"}
        self.step("the store moves to another disk", "mv ~/.mud /big/mud && cd alpha && mud build", "Finished", env=moved)
        self.step("moved: nothing is downloaded or built again", "cd alpha && touch src/main.cpp && mud run", r"fmt \d+",
                  "Fetching|Downloading|Building fmt", env=moved)
        self.step("moved: the project that asks pkg-config", "cd pc && mud run && mud status", "header 1.4 library 1.4",
                  "also takes it|not isolated", env=moved)
        self.step("moved: a shared library", "cd sharer && mud run", r"fmt \d+", env=moved)
        self.step("moved: a library built against it",
                  put("pclib/CMakeLists.txt", PCLIB) + put("pclib/p.c", "#include <zlib.h>\nconst char *p(void) { return ZLIB_VERSION; }\n") +
                  "mud new pcuser && cd pcuser && mud add zlib && mud add pclib --path ../pclib && "
                  "sed -i 's/^pclib.*/pclib = { path = \"..\\/pclib\", deps = [\"zlib\"] }/' mud.toml\n" +
                  put("src/main.cpp", "#include <cstdio>\nextern \"C\" const char* p(void);\nint main() { std::printf(\"built with %s\\n\", p()); }\n") +
                  "mud run", "built with 1.4", env=moved)
        self.step("a library that asks pkg-config, without deps", "cd pcuser && sed -i 's/, deps = .*/ }/' mud.toml && mud build", r"deps", code=1, env=moved)
        self.step("what the documents say of space", "chmod -R u+w /big/mud/src && rm -rf /big/mud/src /big/mud/build && cd alpha && mud run",
                  r"fmt \d+", env=moved)
        self.step("the store deleted", "rm -rf /big/mud/store && cd alpha && mud run", r"fmt \d+", env=moved)
        self.step("tools deleted", "rm -rf /big/mud/tools && cd alpha && mud run", r"fmt \d+", env=moved)
        self.step("uninstall as install.sh says",
                  "export MUD_HOME=/big/mud; curl -fsSL file:///work/install.sh | MUD_DOWNLOAD_URL=file:///dist sh > said; "
                  "grep -A3 uninstall said; sh -c \"$(grep 'rm -rf' said)\"; ls -A ~ /big; ls -A ~/.local ~/.local/bin", "")

    # --- 3: networks -------------------------------------------------------------------------

    def network(self):
        self.install()
        self.step("a first build", "mud new first && cd first && mud add fmt\n" + put("src/main.cpp", FMT) + "mud run", r"fmt \d+")
        self.docker("network", "disconnect", "bridge", self.box)
        here = {"cwd": "/home/user/first"}
        self.step("offline: what is built", "mud run && mud test && mud build --release", "Finished release", **here)
        self.step("offline: from the start", "mud clean && mud run", r"fmt \d+", **here)
        self.step("offline: a new project with a library of the store", "cd .. && mud new second && cd second && mud add fmt && mud run",
                  "Hello from second!", **here)
        self.step("offline: a library that is not there", "mud add yyjson && mud build", "check the network", code=1, **here)
        self.step("offline: remove, update, search, info, status, tree", "mud remove yyjson && mud update && mud search yaml && mud info yyjson && "
                  "mud status && mud tree && mud run", r"fmt \d+", **here)
        self.step("offline: mud index update", "mud index update", "check the network", code=1, **here)
        self.step("offline: mud doctor", "mud doctor", "warn  network", "(?m)^fail", **here)
        self.docker("network", "connect", "bridge", self.box)

        ports = "/tmp/net"
        self.run(f"mkdir -p {ports} && cp /work/tests/distributions/week/stand.py {ports}/ && cd {ports} && "
                 "openssl req -x509 -newkey rsa:2048 -nodes -keyout ca.key -out ca.pem -days 2 -subj '/CN=Corp CA' -addext basicConstraints=critical,CA:TRUE && "
                 "openssl req -newkey rsa:2048 -nodes -keyout s.key -out s.csr -subj /CN=corp && printf 'subjectAltName=DNS:github.com,DNS:codeload.github.com,"
                 "DNS:release-assets.githubusercontent.com,DNS:objects.githubusercontent.com\\n' > ext && openssl x509 -req -in s.csr -CA ca.pem -CAkey ca.key "
                 "-CAcreateserial -out s.pem -days 2 -extfile ext && cat ca.pem >> s.pem && chmod 644 *", root=True)
        for args in ("proxy 8101 p.log", "mitm 8102 m.log s.pem s.key /etc/ssl/certs/ca-certificates.crt", "bad 8103 b.log 403", "bad 8104 c.log 429:120",
                     "drop 8105 d.log 300000"):
            self.docker("exec", "-d", "-w", ports, self.box, "python3", "-I", "stand.py", *args.split())
        self.run("sleep 2; cat /etc/ssl/certs/ca-certificates.crt | wc -l", root=True)

        def proxy(port, home, **more):
            return {"env": {"HTTPS_PROXY": f"http://127.0.0.1:{port}", "MUD_HOME": f"/home/user/{home}", **more}}
        self.step("a proxy", "mud new prox && cd prox && mud add zlib && mud build && mud doctor", "ok    network", "warning", **proxy(8101, "hp"))
        self.step("replaced certificates: mud doctor", "mud doctor", "certificate", **proxy(8102, "hm"))
        self.step("replaced certificates: a build", "mud new corp && cd corp && mud add zlib && mud build", "http.sslCAInfo", code=1, **proxy(8102, "hm"))
        self.step("the CA for curl only", "cd corp && mud build", "http.sslCAInfo", code=1, **proxy(8102, "hm", CURL_CA_BUNDLE=f"{ports}/ca.pem"))
        self.step("the CA for curl only: mud doctor", "mud doctor", "certificate", **proxy(8102, "hm", CURL_CA_BUNDLE=f"{ports}/ca.pem"))
        self.step("the CA for both", f"git config --global http.sslCAInfo {ports}/ca.pem; cd corp && mud build && mud doctor; e=$?; "
                  "git config --global --unset http.sslCAInfo; exit $e", "ok    network", **proxy(8102, "hm", CURL_CA_BUNDLE=f"{ports}/ca.pem"))
        self.run(f"cp {ports}/ca.pem /usr/local/share/ca-certificates/corp.crt && update-ca-certificates", root=True)
        self.step("the CA in the system's store", "mud new corp2 && cd corp2 && mud add zlib && mud build && mud doctor", "ok    network", "warning",
                  **proxy(8102, "hs"))
        for port, status in ((8103, 403), (8104, 429)):
            tell = "later" if status == 429 else "refuse"
            self.step(f"{status}: the index", "cd corp2 && mud index update", tell, code=1,
                      env={"MUD_HOME": "/home/user/hs", "MUD_INDEX": f"http://127.0.0.1:{port}/index#main"})
            self.step(f"{status}: an archive", f"cd corp2 && mud add lib --url http://127.0.0.1:{port}/x.tar.gz", tell, code=1, env={"MUD_HOME": "/home/user/hs"})
            self.step(f"{status}: a repository", f"cd corp2 && mud add lib --git http://127.0.0.1:{port}/x.git", tell, code=1, env={"MUD_HOME": "/home/user/hs"})
        self.step("it drops: a build", "mud new drop && cd drop && mud add fmt && mud build", "broke off", code=1, **proxy(8105, "hd"))
        self.step("it drops: again without", "cd drop && mud build", "Finished", env={"MUD_HOME": "/home/user/hd"})
        ssh = "git config --global url.git@github.com:.insteadOf https://github.com/"
        home = {"env": {"MUD_HOME": "/home/user/hs"}}
        self.step("ssh for github.com, a user without a name", f"{ssh}; cd corp2 && mud index update", "No user exists|ssh", code=1, **home)
        self.run(APT + "openssh-client > /dev/null", root=True)
        self.run("useradd -u 1000 -d /home/user user", root=True)  # ssh wants a user with a name
        self.step("ssh for github.com, a host it does not know", "cd corp2 && timeout 60 mud index update < /dev/null", "[Hh]ost key", code=1, **home)
        self.run("mkdir -p ~/.ssh && ssh-keyscan -t ed25519 github.com > ~/.ssh/known_hosts")
        self.step("ssh for github.com, no key", "cd corp2 && timeout 60 mud index update < /dev/null", "Permission denied", code=1, **home)
        self.step("ssh for github.com, what is fetched", "cd corp2 && mud build", "Finished", **home)
        self.step("ssh for github.com, no key: mud doctor", "mud doctor", "Permission denied", **home)
        self.run("rm ~/.gitconfig")
        self.docker("exec", "-d", self.box, "python3", "-I", "-c", AUTH)
        self.step("a private archive and ~/.netrc", put("priv/CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\nproject(priv C)\nadd_library(priv p.c)\n"
                  "install(TARGETS priv EXPORT p)\ninstall(EXPORT p FILE privConfig.cmake NAMESPACE priv:: DESTINATION lib/cmake/priv)\n") +
                  put("priv/p.c", "int p(void) { return 1; }\n") + "mkdir -p /tmp/served && tar -czf /tmp/served/priv.tar.gz priv && "
                  "printf 'machine 127.0.0.1 login ada password secret\\n' > ~/.netrc && chmod 600 ~/.netrc && cd corp2 && "
                  "mud add priv --url http://127.0.0.1:8110/priv.tar.gz && mud build", "Finished", **home)
        self.step("a private archive without it", "rm ~/.netrc; cd corp2 && mud add priv2 --url http://127.0.0.1:8110/priv.tar.gz", "netrc", code=1, **home)

    # --- 4: people ---------------------------------------------------------------------------

    def people(self):
        self.install()
        self.run("groupadd -g 3000 dev; for u in 1001 1002; do useradd -u $u -U -G dev -m -d /home/u$u u$u; done; chmod 755 /home/user; "
                 "mkdir -p /srv/shared /srv/plain /srv/proj && chgrp dev /srv/shared /srv/proj && chmod 2775 /srv/shared /srv/proj && chown 1001 /srv/plain", root=True)
        make = "mud new app && cd app && mud add fmt\n" + put("src/main.cpp", FMT) + "mud run"
        self.of(1001, "ada's own home", f"cd ~ && {make}", r"fmt \d+")
        self.of(1002, "bob's own home", f"cd ~ && {make}", r"fmt \d+")
        self.of(1001, "a shared home: ada", f"mkdir -p ~/s && cd ~/s && {make}", r"fmt \d+", MUD_HOME="/srv/shared")
        self.of(1002, "a shared home: bob", f"mkdir -p ~/s && cd ~/s && {make}", "MUD_HOME", MUD_HOME="/srv/shared", code=1)
        self.of(1002, "a shared home: mud doctor", "mud doctor", "for one user", MUD_HOME="/srv/shared", code=1)
        self.run("chmod -R g+w /srv/shared", root=True)
        self.of(1002, "a shared home, writable: bob", "cd ~/s/app && mud add fmt && mud run", "for one user", MUD_HOME="/srv/shared", code=1)
        self.of(1001, "a home that is not the group's: ada", f"mkdir -p ~/n && cd ~/n && {make}", r"fmt \d+", MUD_HOME="/srv/plain")
        self.of(1002, "a home that is not the group's: bob", f"mkdir -p ~/n && cd ~/n && {make}", "MUD_HOME", code=1, MUD_HOME="/srv/plain")
        self.of(1001, "one project folder: ada", f"umask 002; cd /srv/proj && {make} && git init -q . && ls -la .mud", r"fmt \d+")
        self.of(1002, "one project folder: bob", "cd /srv/proj/app && mud run", "")
        self.step("sudo mud build", "cd /home/u1001/app && HOME=/home/u1001 /home/user/.local/bin/mud build --release", "", root=True)
        self.of(1001, "after sudo", "cd ~/app && mud build --release && mud run", r"fmt \d+")
        self.of(1001, "after sudo and an edit", "cd ~/app && echo >> src/main.cpp && mud build --release", "sudo chown -R 1001", code=1)
        self.of(1001, "after sudo: mud doctor", "mud doctor", "sudo chown -R 1001", code=1)
        self.step("what it says", "chown -R 1001 /home/u1001/.mud", root=True)
        self.of(1001, "after that, another project", "mkdir -p ~/two && cd ~/two && mud new app && cd app && mud add fmt && mud build --release", "Finished")
        self.of(1001, "and the project", "cd ~/app && mud build --release", "Finished|make that folder and what is in it writable", code=1)
        self.step("sudo in a new project", "cd /home/u1002 && HOME=/home/u1002 /home/user/.local/bin/mud new rooted && cd rooted && "
                  "HOME=/home/u1002 /home/user/.local/bin/mud build", "", root=True)
        self.of(1002, "after sudo, a project of root", "cd ~/rooted && mud build", "", code=1)
        self.of(1001, "a home where no program may run", f"mkdir -p /dev/shm/h && cd /dev/shm/h && {make}", "noexec", code=1, MUD_HOME="/dev/shm/h/mud")
        self.of(1001, "a project where no program may run", f"cd /dev/shm/h && rm -rf app && {make}", "noexec", code=1)
        self.step("a workspace", "mkdir ws && cd ws && printf '[workspace]\\nmembers = [\"greet\", \"apps/*\"]\\n' > mud.toml && mud new greet --lib && "
                  "mkdir apps && cd apps && mud new teller && mud new clerk && (cd teller && mud add greet fmt) && (cd clerk && mud add greet) && cd .. && "
                  "mud build && mud test && mud run -p clerk && mud status && mud tree && grep -c '\"file\"' compile_commands.json && "
                  "mud build --release -p clerk && cd greet && mud test && mud build", "100% tests passed")
        git = "git -c user.name=u -c user.email=u@example.com"
        self.step("a library in its own repository", "mud new shapes --lib && cd shapes && git init -q -b main . && git add -A && " + git +
                  " commit -qm one && cd .. && git clone -q --bare shapes shapes.git && mud new user1 && cd user1 && "
                  "mud add shapes --git file:///home/user/shapes.git && mud run && cd ../shapes && echo '// two' >> src/shapes.cpp && " + git +
                  " commit -qam two && git push -q ../shapes.git main && cd ../user1 && mud run && mud update && mud run && mud tree", "Updating shapes")
        self.step("its history is rewritten", "cd shapes && " + git + " commit -q --amend -m again && git push -qf ../shapes.git main && git -C ../shapes.git gc -q --prune=now; "
                  "cd ../user1 && MUD_HOME=/home/user/other mud build", "mud update shapes", code=1)
        self.step("and what it says helps", "cd user1 && export MUD_HOME=/home/user/other && mud update shapes && mud build", "Finished")

    # --- 5: images and sessions without a terminal ---------------------------------------------

    def images(self):
        self.install()
        self.step("a project", "mud new app && cd app && mud add fmt\n" + put("src/main.cpp", FMT) + "mud run", r"fmt \d+")
        self.step("no terminal: setsid", "cd app && touch src/main.cpp && setsid --wait mud build < /dev/null > log 2>&1; cat -v log", "Finished", r"\^\[|\^M")
        self.step("no terminal: nohup", "cd app && touch src/main.cpp && (nohup mud build > log2 2>&1 &) ; sleep 8; cat -v log2", "Finished", r"\^\[|\^M")
        self.step("no terminal: an error", "cd app && echo 'int main() { return x; }' > src/main.cpp && setsid --wait mud build < /dev/null", "error", code=1)
        self.run("cp -R app app2 && cd app2 && " + put("src/main.cpp", FMT))
        self.of(1000, "a shell without HOME and TERM", "cd /home/user/app2 && env -u HOME -u TERM mud run", "MUD_HOME", code=1, home="/home/user")
        self.of(1000, "a shell without TERM", "cd /home/user/app2 && env -u TERM mud run", r"fmt \d+", home="/home/user")
        # On the machine itself, from here on: the script's own folder is the image's context.
        context = pathlib.Path("/tmp") / f"mud-image-{self.box}"
        import shutil
        import subprocess
        shutil.copytree(self.dist, context / "dist", ignore=shutil.ignore_patterns("bin"))
        shutil.copy(run.REPO / "install.sh", context)
        (context / "app/src").mkdir(parents=True)
        (context / "app/mud.toml").write_text('[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\nfmt = "12.2.1"\n')
        (context / "app/src/main.cpp").write_text(FMT)
        (context / "Dockerfile").write_text(DOCKERFILE)

        def host(name, line, holds="", lacks=None):
            got = subprocess.run(["bash", "-c", line], cwd=context, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
            self.write(f"\n=== {name}\nhost$ {line}\n{got.stdout}[exit {got.returncode}]\n")
            wrong = f"exit {got.returncode}" if got.returncode else "" if run.re.search(holds, got.stdout) else f"no `{holds}`"
            if not wrong and lacks and run.re.search(lacks, got.stdout):
                wrong = f"`{run.re.search(lacks, got.stdout)[0]}` in the output"
            self.note(name, not wrong, wrong)
        build = "DOCKER_BUILDKIT=1 docker build --progress=plain -t mud-week . 2>&1"
        host("an image with a cache mount", f"{build} && docker build -q --target tools -t mud-week-tools . && docker run --rm mud-week", r"fmt \d+")
        host("the image again after an edit", f"echo '// edited' >> app/src/main.cpp && {build} && docker run --rm mud-week", r"fmt \d+",
             "Building fmt|Downloading|Fetching")
        host("a devcontainer: the project of another user id", "mkdir -p dev && cp -R app dev/ && sudo chown -R 1234:1234 dev && "
             "docker run --rm -v $PWD/dev/app:/w -w /w mud-week-tools sh -c 'id -u; git init -q .; mud run; ls -lan . .mud'", r"fmt \d+")
        host("a devcontainer: as the documents say", "cp -R app own && docker run --rm -u $(id -u):$(id -g) -e HOME=/tmp -v $PWD/own:/w -w /w mud-week-tools "
             f"mud run && cd own && MUD_HOME=/tmp/hosthome {self.dist}/bin/mud run", r"(?s)fmt \d+.*fmt \d+")
        host("a devcontainer: a user who may not write it", "docker run --rm -u 1000 -e HOME=/tmp/h -v $PWD/dev/app:/w -w /w mud-week-tools sh -c 'mud run'; true",
             "writable")
        host("a devcontainer: root's .mud and then the host's user", "sudo chown -R $(id -u) dev/app/src dev/app/mud.toml; cd dev/app && ls -lan .mud | head -3; "
             f"MUD_HOME=/tmp/hosthome {self.dist}/bin/mud run; true", "")
        shutil.rmtree(context, ignore_errors=True)


AUTH = """
import base64, http.server, os
os.makedirs("/tmp/served", exist_ok=True); os.chmod("/tmp/served", 0o777); os.chdir("/tmp/served")
class H(http.server.SimpleHTTPRequestHandler):
    def do_GET(self):
        if self.headers.get("Authorization") != "Basic " + base64.b64encode(b"ada:secret").decode():
            self.send_response(401); self.send_header("WWW-Authenticate", 'Basic realm="x"'); self.send_header("Content-Length", "0"); self.end_headers(); return
        super().do_GET()
http.server.HTTPServer(("127.0.0.1", 8110), H).serve_forever()
"""

# Written from the documents: what to install, the script, and MUD_HOME in a cache mount.
DOCKERFILE = """# syntax=docker/dockerfile:1
FROM debian:stable AS tools
RUN apt-get update -qq && apt-get install -y -qq build-essential git curl > /dev/null
COPY dist /dist
COPY install.sh /
RUN MUD_DOWNLOAD_URL=file:///dist MUD_INSTALL_DIR=/usr/local/bin sh /install.sh
FROM tools AS build
WORKDIR /src
COPY app .
RUN --mount=type=cache,target=/root/.mud mud build --release
FROM debian:stable-slim
COPY --from=build /src/.mud/build/release/bin/app /app
CMD ["/app"]
"""


if __name__ == "__main__":
    run.SYSTEMS.clear()
    run.SYSTEMS.update(PARTS)
    run.Machine = Week
    sys.exit(run.main())
