# Security

## Report a vulnerability

Report it in private, on the [Security tab](https://github.com/flicksell/mudskipper/security/advisories/new) of this repository ("Report a vulnerability"). Do not open an issue for it. Say what an attacker controls, what they gain, and how to see it happen: the version (`mud --version`), the system and the steps.

You get an answer there, and a new version with the fix. Only the newest release is fixed.

## What `mud` trusts

**`mud` runs the build scripts of the libraries you add, as your user.** So does every CMake build. A library's `CMakeLists.txt`, and the commands of its recipe, can do whatever you can. `mud` is not a sandbox: add a library only when you would run its code. The same holds for the project you build.

`mud` promises that what is built is what was chosen: the commit or the SHA-256 in `mud.lock`, from the source that `mud.toml`, the index or the project's own CMake files name.

## What counts

These are vulnerabilities:

- `mud` builds other source than the pinned commit or hash, or takes a source from a `mud.lock` that nothing else names;
- an archive, a repository or an index writes outside the folders it belongs in, or runs code before its library is built;
- a command that only reads (`mud status`, `tree`, `search`, `info`, `doctor`) runs code of the project;
- a password or token in an address ends up in `mud.lock`, in a file of the store or in the output;
- an install script installs an archive that does not match its checksum.

These are not: what a library's or a project's own build scripts do to the machine, and a library with a vulnerability of its own. For the latter, open an issue in the [index](https://github.com/flicksell/mudskipper-index), so that the version can be withdrawn.
