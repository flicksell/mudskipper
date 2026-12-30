#include "ix_dia_sdk.hpp"

#include <windows.h>

#include <dia2.h>

bool ix_dia_sdk_has_source() { return CLSID_DiaSource.Data1 != 0; }
