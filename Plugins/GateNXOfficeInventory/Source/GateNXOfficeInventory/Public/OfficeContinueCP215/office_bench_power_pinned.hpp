#pragma once
#include <array>
// Optional locally verified socket data; the public profile contains no sockets.
#include "office_bench_power_rules.hpp"
namespace office::bench::power::pinned {
#if __has_include("OfficeSockets.private.inl")
#include "OfficeSockets.private.inl"
#else
inline constexpr V BenchConnector{};
inline constexpr double OutletFaceOffset=0.;
inline constexpr std::array<Socket,0> Active{};
#endif

}
