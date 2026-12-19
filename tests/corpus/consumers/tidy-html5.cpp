#include <tidy.h>

int main() {
    TidyDoc doc = tidyCreate();
    if (!doc) return 1;
    const char *ver = tidyLibraryVersion();
    tidyRelease(doc);
    return ver != nullptr ? 0 : 1;
}
