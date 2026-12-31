# Problems with libraries

What to do when a library can't be found, downloaded or compiled. For other problems, see [Troubleshooting](troubleshooting.md).

## Finding it

### Not in the index

```text
error: `png` is not in the index
  help: the package is called `libpng`: mud add libpng
```

Use the name in `help`, or look with `mud search`. If the library isn't there, you can [add it from its source](adding-libraries.md).

### The URL belongs to a library of the index

```text
error: the URL given for `myfmt` belongs to the index package `fmt`
  help: add it under that name: mud add fmt
```

Use the name that `help` gives. For a fork, use that name together with `--git <your url>`.

### The index has a lower version

```text
error: `fmt` asks for version 99 or higher, but the index has 12.2.1
```

```text
error: `spdlog` asks for `fmt` 99 or higher, but the index has 12.2.1
```

The version you want isn't in the index yet. Take it from the library's repository: `fmt = { git = "...", tag = "..." }`.

### Tag not found

```text
error: `fmt`: tag `99.9` not found in https://github.com/fmtlib/fmt
  help: available tags: 0.10.0, 0.12.0, 0.8.0, ...
```

Write the tag as the repository does. It is often `v1.2.0`, not `1.2.0`.

### Two libraries ask for a third in different ways

The message is `ask for <name> in different ways`. Decide for both, with an entry for the third library in [`[overrides]`](library-settings.md#change-a-library-that-another-one-brings).

## Downloading it

### A download breaks off

```text
error: `zlib`: cannot download https://example.com/zlib.tar.gz: curl: (28) Operation too slow. Less than 1 bytes/sec transferred the last 60 seconds
  help: the connection broke off: check the network connection and try again
```

Run the command again.

### Behind a proxy

You see `Could not resolve host: github.com`, though your browser finds it, or `The requested URL returned error: 407`.

Set `HTTPS_PROXY`, for example to `http://proxy.example.com:8080`. `mud` doesn't use the proxy from the settings of Windows or macOS. If the proxy wants a password (407), write `http://<name>:<password>@proxy.example.com:8080`, with `%40` for an `@` in the password.

### A certificate is not trusted

```text
error: `zlib`: cannot fetch https://github.com/madler/zlib: unable to access 'https://github.com/madler/zlib/': SSL certificate problem: self signed certificate in certificate chain
  help: this machine does not trust the certificate it was shown: on a network that puts its own in place of the server's, set CURL_CA_BUNDLE to the file with that network's certificate, and run `git config --global http.sslCAInfo <file>` for git
```

The network of your company or school uses a certificate of its own. Ask for the file, and do what `help` says.

If the certificate is already installed on your Windows machine, run `git config --global http.sslBackend schannel` instead.

In a small Debian or Ubuntu container, the list of certificates may be missing: `apt install ca-certificates`.

### The server refuses

The message is `The requested URL returned error: 403`, `401` or `429`.

With 429, you asked too often: wait a few minutes. GitHub may say 403 for the same reason. Otherwise the server wants a [login](dependencies.md#private-repositories).

### A URL with a password

```text
error: mud.toml:7: `dependencies.fmt.git` holds a user name or a password
```

Take it out, because other people read this file. [Private repositories](dependencies.md#private-repositories) shows what to do instead.

### `checksum mismatch`

The archive isn't the one it was before. Run the command again, in case the download was damaged. If the message stays, find out why the file changed before you change `sha256`.

### The pinned commit cannot be used

The message says that `mud.lock` has a commit `which cannot be used`. The library's author moved the tag or the branch, or somebody edited `mud.lock`. Find out why. Then `mud update <name>` takes what is there now.

### An archive unpacks to too much

The message is `it unpacks to over 250 times its size`. `mud` stops because such an archive can fill your disk. If you trust it, build once with `MUD_UNPACK_LIMITS=off`.

### The disk is full, or mud's folder cannot be written

```text
error: cannot create folder /home/ada/.mud/projects: Permission denied
  help: mud keeps its files in /home/ada/.mud: make that folder and what is in it writable for you, or set MUD_HOME to another folder
```

Do what `help` says. After a full disk, free some space and run the command again.

## Compiling it

When a library doesn't compile, `mud` prints the output of the step that failed, and `help` names the file with all of it.

### A tool is not installed

The message is ``error: `<name>` needs `<tool>`, which is not installed``. The library runs this program while it is compiled. Install it with the command in `help`.

On macOS, `mud` doesn't look in Homebrew's folders. `help` gives you the line for `mud.toml` that allows it.

### Installs a shared library

```text
error: `shlib` installs a shared library: lib/libshlib.dylib
  help: set the library's own option that switches its shared build off, in `options`; for the shared library itself, set `BUILD_SHARED_LIBS = true` there
```

Look for the option in the library's `CMakeLists.txt`, and set it in `options`. If you want the shared library, [ask for it](dependencies.md#use-a-shared-library).

### No default target to link

```text
error: `multi` has no default target to link; it exports multi::alpha, multi::beta
  help: choose in mud.toml: multi = { ..., targets = ["multi::alpha"] }, or, as the library's author, in its own mud-package.toml: targets = ["multi::alpha"]
```

The library has several parts. List the ones you use in `targets`.

### No `CMakeLists.txt`

```text
error: `cdict` has no CMakeLists.txt
  help: set `subdir` to the folder that holds it; a library without a CMake build needs a `build` recipe, in mud.toml or in the library's own mud-package.toml
```

If the file is in a subfolder, set `subdir`. If the library has none, [tell `mud` how to build it](adding-libraries.md#a-library-without-cmake).

### Installs nothing

```text
error: `noinst` installs nothing
  help: the library has no install rules, or they are behind an option
```

Look for an option such as `MYLIB_INSTALL`. If there is none, [name the library's source files](adding-libraries.md#a-library-without-cmake).

### A header of the library itself is missing

The library probably uses git submodules. Set `submodules = true`.

### Picked up a file from the machine

The message is ``error: `<name>` picked up <path> from the machine``. The library used a file that other machines may not have. Add the library that the file belongs to with `mud add`, or turn the feature off in `options`.

### Builds on other systems only

The message is ``error: `<name>` requires `pthreads4w`, and the index builds `pthreads4w` on windows only``. Turn off the feature that needs it.

### A recipe is refused

```text
error: `mk` would be built with the `commands` recipe of its own mud-package.toml, which MUD_NO_PACKAGE_COMMANDS refuses
```

The library runs its own commands to build, and you have forbidden that. If you trust it, unset the variable.

### A library in the store is damaged

The message is `a library in the store is damaged: delete <folder> and build again`. Do that. On a build server, [delete the cache](continuous-integration.md#when-the-cache-is-damaged). If it comes back, check your disk.
