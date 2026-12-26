#include <trantor/utils/Date.h>

int main() {
    return trantor::Date::now().microSecondsSinceEpoch() > 0 ? 0 : 1;
}
