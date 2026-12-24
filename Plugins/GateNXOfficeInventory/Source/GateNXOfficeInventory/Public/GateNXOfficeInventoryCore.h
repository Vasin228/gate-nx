#pragma once
#include "OfficeCells209.h"
#include <array>
#include <cstdint>

namespace gatenx::craft { class Session; }
namespace gatenx::gear {
namespace cells = office::cells209;
enum class WorldRule : unsigned char { LegacyUnknown, NightOff, NightOn };
using Counts = std::array<std::int32_t, cells::Rows.size()>;
class Inventory {
    friend class ::gatenx::craft::Session; // Validate a complete recipe exchange before writing once.
    cells::Holdings owned_{};
    bool ready_ = false, explicitRule_ = false;
public:
    // Replaces an observed material ledger atomically. Never grants or spends items.
    bool sync(const Counts& counts, bool equipped, WorldRule rule) noexcept {
        if (rule != WorldRule::LegacyUnknown && rule != WorldRule::NightOff && rule != WorldRule::NightOn) return false;
        const bool known = rule != WorldRule::LegacyUnknown;
        if (equipped && !known) return false; // CP215 equipped receipt requires known Office rule
        cells::Holdings candidate{};
        candidate.worn = equipped;
        for (std::size_t i = 0; i < counts.size(); ++i) {
            if (counts[i] < 0 || static_cast<unsigned>(counts[i]) > cells::Rows[i].cap * cells::Equipped) return false;
            candidate.units[i] = static_cast<unsigned>(counts[i]);
        }
        if (!cells::project(candidate).ready) return false;
        owned_ = candidate; explicitRule_ = known; ready_ = true;
        return true;
    }
    void clear() noexcept { *this = {}; }
    cells::Grid view() const noexcept { return ready_ ? cells::project(owned_) : cells::Grid{}; }
    bool canFit(cells::Item item, int delta) const noexcept {
        return ready_ && cells::fitsOne(owned_, item, delta);
    }
    unsigned count(cells::Item item) const noexcept {
        return ready_ && cells::index(item) < cells::Rows.size() ? owned_.count(item) : 0;
    }
    cells::Gear toggle(bool inventoryOpen, bool paused, bool recipeOpen) noexcept {
        if (!ready_ || !inventoryOpen || paused || recipeOpen) return cells::Gear::Unavailable;
        return cells::toggle(owned_, explicitRule_);
    }
};
}
