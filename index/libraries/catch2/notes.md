## Use it

A test file needs no `main`: the library brings one. Add it with `mud add catch2 --dev`, and write a file in `tests/`:

```cpp
#include <catch2/catch_test_macros.hpp>

TEST_CASE("one and one") { REQUIRE(1 + 1 == 2); }
```
