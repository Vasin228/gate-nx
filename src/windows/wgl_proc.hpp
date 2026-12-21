#pragma once
#include <windows.h>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace gate::wgl {
// Generic Windows platform shim extracted from the native desktop renderer.
// Requires a current context on this thread. Core 1.1 functions should be
// called directly from opengl32; this helper is for extension entry points.
template<class T>
T require(const char* name) {
    auto proc = wglGetProcAddress(name);
    const auto value = reinterpret_cast<std::uintptr_t>(proc);
    // Some Windows drivers return one of these sentinel values for a miss.
    if (!proc || value <= 3 || value == ~std::uintptr_t{0})
        throw std::runtime_error(std::string("Required WGL entry missing: ") + name);
    return reinterpret_cast<T>(proc);
}
}
