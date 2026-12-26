#include <steam/steamnetworkingsockets.h>
#include <steam/isteamnetworkingutils.h>

int main() {
    SteamNetworkingIPAddr address;
    address.Clear();
    return address.ParseString("127.0.0.1:27015") && address.m_port == 27015 ? 0 : 1;
}
