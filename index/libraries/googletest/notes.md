## Use it

Add it with `mud add googletest --dev`. Every file in `tests/` is a program and needs a `main`. GoogleTest has one in a library of its own, which you name in `mud.toml`:

```toml
[dev-dependencies]
googletest = { version = "1.18.0", targets = ["GTest::gtest_main"] }
```

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| Mocks | | `targets = ["GTest::gmock_main"]` | Has GoogleTest and a `main` too. |
