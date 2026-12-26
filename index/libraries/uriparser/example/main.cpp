#include <uriparser/Uri.h>

int main() {
    UriUriA uri;
    const char* error = nullptr;
    if (uriParseSingleUriA(&uri, "http://example.com/a", &error) != URI_SUCCESS) return 1;
    uriFreeUriMembersA(&uri);
    return 0;
}
