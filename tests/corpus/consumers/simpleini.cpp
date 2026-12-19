#include <SimpleIni.h>

int main() {
    CSimpleIniA ini;
    if (ini.LoadData("[s]\nk=42\n") < 0) return 1;
    return ini.GetLongValue("s", "k", 0) == 42 ? 0 : 1;
}
