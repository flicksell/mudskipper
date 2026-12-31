## Use it

Add it with `mud add doctest --dev`. Every file in `tests/` is a program, and doctest gives it a `main` if you ask for one before the `#include`:

```cpp
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

TEST_CASE("one and one") { CHECK(1 + 1 == 2); }
```
