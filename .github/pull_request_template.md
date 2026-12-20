<!-- Adding or changing a library in the index? See CONTRIBUTING.md. -->

## What and why

## For an index entry

- [ ] `registry/<name>.toml` pins a release: `tag` with the full `rev`, or `url` with `sha256`
- [ ] A consumer in `tests/corpus/consumers/` or `tests/corpus/consumers.toml`
- [ ] Tried locally with `MUD_REGISTRY=$PWD/registry python3 tests/corpus/run.py --mud build/mud --only <name>`
- [ ] Platforms it does not build on, and why:
