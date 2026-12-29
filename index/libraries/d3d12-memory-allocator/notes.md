## Use it

It is built with the Direct3D headers of the Windows SDK. In a program that also uses [directx-headers](../directx-headers), include those first, so that both see the newer ones:

```cpp
#include <directx/d3dx12.h>
#include <D3D12MemAlloc.h>
```
