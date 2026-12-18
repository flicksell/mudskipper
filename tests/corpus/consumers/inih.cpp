#include <INIReader.h>
#include <ini.h>

int main() {
    INIReader r("[s]\nk=42\n", 10);
    return r.ParseError() == 0 && r.GetInteger("s", "k", 0) == 42 ? 0 : 1;
}
