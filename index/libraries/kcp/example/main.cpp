#include <ikcp.h>

int main() {
    ikcpcb* control = ikcp_create(1, nullptr);
    int waiting = ikcp_waitsnd(control);
    ikcp_release(control);
    return waiting;
}
