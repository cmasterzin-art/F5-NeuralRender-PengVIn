#pragma once
#include "../windows.h"
namespace Microsoft::WRL {
template <class T> class ComPtr {
    T* p = nullptr;
  public:
    ComPtr() = default; ComPtr(std::nullptr_t) {} ComPtr(T* q) : p(q) { if (p) p->AddRef(); }
    ComPtr(const ComPtr& o) : ComPtr(o.p) {} ComPtr(ComPtr&& o) noexcept : p(o.p) { o.p = nullptr; } ~ComPtr() { Reset(); }
    ComPtr& operator=(ComPtr o) noexcept { std::swap(p, o.p); return *this; }
    bool operator==(std::nullptr_t) const { return !p; } T* Get() const { return p; } T* operator->() const { return p; } explicit operator bool() const { return p; }
    T** GetAddressOf() { return &p; } T** ReleaseAndGetAddressOf() { Reset(); return &p; } T** operator&() { return ReleaseAndGetAddressOf(); }
    T* Detach() { T* q = p; p = nullptr; return q; } void Attach(T* q) { Reset(); p = q; }
    ULONG Reset() { ULONG n = 0; if (T* q = p) { p = nullptr; n = q->Release(); } return n; }
};
}
