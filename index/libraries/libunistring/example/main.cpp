#include <unistring/version.h>
#include <unigbrk.h>

int main() {
    return _libunistring_version > 0 && uc_is_grapheme_break('a', 'b') ? 0 : 1;
}
