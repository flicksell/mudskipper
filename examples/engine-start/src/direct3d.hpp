#pragma once

#include <string>

// Opens a Direct3D 12 device, makes a buffer on it, and says in one line what happened.
// False only when a device opened and then did not work.
bool try_direct3d(std::string& what);
