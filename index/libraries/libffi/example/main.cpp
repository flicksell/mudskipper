#include <ffi.h>

int main() {
    ffi_cif cif{};
    return ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 0, &ffi_type_void, nullptr) == FFI_OK ? 0 : 1;
}
