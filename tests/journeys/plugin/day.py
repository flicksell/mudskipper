"""A program that loads its plugins while it runs: shared libraries, built beside it in a workspace."""


def play(me):
    me.write("mud.toml", '[workspace]\nmembers = ["effect-api", "shout", "reverse", "host"]\n')
    me.write(".gitignore", ".mud/\ncompile_commands.json\n")
    me.run("mud new effect-api --lib", has=["Creating library"])
    me.run("mud new shout --lib", has=["Creating library"])
    me.run("mud new reverse --lib", has=["Creating library"])
    me.run("mud new host", has=["Creating application"])
    for package in ("effect-api", "shout", "reverse"):  # the examples that `mud new` made
        for made in [*(me.cwd / package).rglob("*.cpp"), *(me.cwd / package).rglob("*.hpp")]:
            me.delete(made.relative_to(me.cwd).as_posix())
    me.take("effect-api/include/effect/effect.h", "shout/src/shout.cpp", "shout/tests/shout.cpp",
            "reverse/src/reverse.cpp", "host/src/plugin.hpp", "host/src/plugin.cpp", "host/src/main.cpp")
    for plugin in ("shout", "reverse"):
        me.write(f"{plugin}/mud.toml", (me.cwd / plugin / "mud.toml").read_text(encoding="utf-8")
                 + '\n[lib]\ntype = "shared"\n')
        me.run(f"mud add effect-api -p {plugin}", has=["Adding effect-api"])
    me.run("mud add effect-api -p host", has=["Adding effect-api"])
    me.run("mud build", has=["Finished dev", "isolated"])
    folder = plugins(me, "dev")
    me.run(f"mud run -p host -- {folder} hello", has=["reverse: olleh", "shout: HELLO"])
    me.run("mud test", has=["100% tests passed"])

    me.run("mud add fmt -p host", has=["Adding fmt"])
    me.write("host/src/main.cpp", (me.files / "host/later/src/main.cpp").read_text(encoding="utf-8"))
    me.run(f"mud run -p host -- {folder} hello", has=["   reverse: olleh", "     shout: HELLO"])
    me.run("mud build --release", has=["Finished release"])
    me.run(f"{me.program('host', 'release')} {plugins(me, 'release')} hello", has=["shout: HELLO"])
    me.run("mud update", has=["up to date"])
    me.run("mud remove fmt -p host", has=["Removing fmt"])
    me.take("host/src/main.cpp")
    me.run("mud build", has=["Finished dev"])

    # A plugin alone is built again, and the program takes the new one without being built.
    me.edit("reverse/src/reverse.cpp", 'return "reverse"', 'return "backwards"')
    me.run("mud build -p reverse", has=["Finished dev"], lacks=["host"])
    me.run(f"{me.program('host')} {folder} hello", has=["backwards: olleh"])

    me.rename("host/src/plugin.cpp", "host/src/loading.cpp")
    me.run("mud build", has=["loading.cpp", "Finished dev"])
    me.take("host/src/bin/plugin-names.cpp")
    me.run(f"mud run -p host --bin plugin-names -- {folder}", has=["backwards", "shout"])
    me.breaks("shout/src/shout.cpp", "size_t i = 0;", "size_t j = 0;", ["'i'"])
    me.ends_the_day(packages=["effect-api"])


def plugins(me, profile):
    """The folder with the plugins, as one finds it by looking for them."""
    found = [path for path in (me.cwd / ".mud" / "build" / profile).rglob("*shout*")
             if path.suffix in (".so", ".dylib", ".dll")]
    if not found:
        raise FileNotFoundError(f"no plugin in the {profile} build")
    return found[0].parent.relative_to(me.cwd).as_posix()
