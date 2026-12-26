#include <trompeloeil.hpp>

struct Shop {
    MAKE_MOCK1(price, int(int));
};

int main() {
    Shop shop;
    REQUIRE_CALL(shop, price(2)).RETURN(20);
    return shop.price(2) == 20 ? 0 : 1;
}
