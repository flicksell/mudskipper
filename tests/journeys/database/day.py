"""A program with an SQLite database whose tables change: contacts, and their mail addresses later."""

from person import WINDOWS

GTEST = 'googletest = { version = "1.18.0", targets = ["GTest::gtest_main"] }'


def play(me):
    me.run("mud new contacts")
    me.cd("contacts")
    me.run("mud search sqlite", has=["sqlite3", "sqlitecpp"])
    me.run("mud info sqlitecpp", has=["C++ interface to SQLite"])
    me.run("mud add sqlitecpp", has=["Adding sqlitecpp"])
    me.take("include/contacts/book.hpp", "src/book.cpp", "src/main.cpp")
    me.run("mud build", has=["Building sqlite3", "Finished dev", "isolated"])
    me.run('mud run -- add "Ada Lovelace"')
    me.run('mud run -- add "Grace Hopper"')
    me.run("mud run -- find ada", has=["Ada Lovelace"], lacks=["Grace"])
    me.run("mud run -- version", has=["tables of version 1, SQLite 3."])
    me.run("mud run", code=2, has=["usage: contacts"])

    me.run("mud add googletest --dev", has=["Adding googletest"])
    me.take("tests/book.cpp")
    me.run("mud test", code=1, has=["has no main()", "GTest::gtest_main"])
    me.edit("mud.toml", 'googletest = "1.18.0"', GTEST)
    me.run("mud test", has=["100% tests passed"])
    me.take("src/book.cpp", version="later")
    me.run("mud test", has=["100% tests passed"])
    me.run("mud run -- version", has=["tables of version 2"])
    me.run("mud run -- find", has=["Ada Lovelace", "Grace Hopper"])
    me.run('mud run -- add "Alan Turing" alan@example.com')
    me.run("mud run -- find alan", has=["Alan Turing <alan@example.com>"])

    me.run("mud add fmt", has=["Adding fmt"])
    me.take("src/main.cpp", version="later")
    me.run("mud run -- find", has=["Alan Turing          alan@example.com"])
    me.run("mud build --release", has=["Finished release"])
    me.run(f"{me.program('contacts', 'release')} find grace", has=["Grace Hopper"])
    me.update()
    me.run("mud tree", has=["sqlitecpp", "sqlite3"])
    me.run("mud remove fmt", has=["Removing fmt"])
    me.take("src/main.cpp")
    me.run("mud build", has=["Finished dev"])

    me.rename("src/book.cpp", "src/address_book.cpp")
    me.run("mud build", has=["Configuring", "Finished dev"])
    me.take("src/bin/import-contacts.cpp")
    me.write("new.csv", "Edsger Dijkstra;edsger@example.com\nBarbara Liskov;barbara@example.com\n")
    me.run("mud build", has=["Finished dev"])
    me.run(f"{'Get-Content' if WINDOWS else 'cat'} new.csv | mud run --bin import-contacts", has=["imported 2"])
    me.run("mud run --bin contacts -- find dijkstra", has=["edsger@example.com"])
    me.breaks("src/address_book.cpp", "insert.exec();", "insert.execute();", ["execute"])
    me.ends_the_day(["sqlitecpp", "googletest"], brought=["sqlite3"])
