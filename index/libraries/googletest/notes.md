## Use it

Add it with `mud add googletest --dev`. A file in `tests/` that has only `TEST`s builds and runs: GoogleTest's own `main` is linked for you. A test file with a `main` of its own keeps that one.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| Mocks | | `targets = ["GTest::gmock_main"]` | Has GoogleTest and a `main` too. |
