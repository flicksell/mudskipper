# The lockfile, `mud.lock`

`mud.lock` holds the exact version of every library in your project, so that everyone who builds it gets the same ones. `mud` writes it. You commit it, and don't edit it.

An entry looks like this:

```toml
[[package]]
name = "fmt"
version = "12.2.1"
source = "git+https://github.com/fmtlib/fmt?tag=12.2.1#208219daff58f2a7438f6931cc2ddc358acf33ef"
entry = '''
name = "fmt"
version = "12.2.1"
...
'''
```

`source` is where the library comes from, with the exact commit or checksum. `entry` is what the index said about it when you added it. The file is the same on every system.

## When it changes

| What you do | What happens |
|---|---|
| `mud add`, `mud remove` | A library is added or removed |
| `mud build` | Libraries that your libraries need are added. If you changed `mud.toml`, so are those changes |
| `mud update` | Every library moves to its newest version, but not across a [breaking release](dependencies.md#breaking-releases). Libraries that nothing needs any more are taken out |
| `mud update <name>` | The same for one library |

Build once after `mud add` or `mud update`, and then commit the file.

A library from a folder (`path`) has no version in it, so it isn't the same for everyone.

## When something is wrong

- **A merge conflict:** keep one side whole and build. See [Troubleshooting](troubleshooting.md#a-merge-conflict-in-mudlock).
- **`which cannot be used`:** the library's author moved the tag, or somebody edited the file. See [The pinned commit cannot be used](troubleshooting-libraries.md#the-pinned-commit-cannot-be-used).
- **Written by a newer `mud`:** [upgrade yours](install.md#upgrade).
- **Not valid:** take the file back from git. If you delete it, your libraries move to other versions.
