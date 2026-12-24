#pragma once
#include <cmath>

namespace office::janitor::pinned {
#if __has_include("OfficeAnnex.private.inl")
#include "OfficeAnnex.private.inl"
#else
inline bool within(double,double){return false;}
#endif

}
