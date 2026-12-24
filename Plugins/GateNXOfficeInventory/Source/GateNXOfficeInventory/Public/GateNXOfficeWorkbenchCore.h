#pragma once
#include "GateNXOfficeInventoryCore.h"
#include "WorkbenchCP215/office_bench_craft_rules.hpp"
#include "WorkbenchCP215/OfficeEscape.h"

namespace gatenx::craft {
namespace cp = office::bench::craft;
namespace cells = office::cells209;
enum class Link : unsigned char { Unpowered, LinkedDay, LinkedNight, LinkedUnknown };
struct Context {
    bool targetPlacedBench=false, carryingPowerCable=false;
    Link power=Link::Unpowered;
    bool routeStillValid=false, recipeResourcesReady=false;
};
inline cp::Gate gate(Context c) noexcept {
    if (!c.targetPlacedBench) return cp::Gate::NeedBench;
    if (c.carryingPowerCable) return cp::Gate::Unpowered;
    if (c.power==Link::LinkedUnknown) return cp::Gate::PowerUnknown;
    if ((c.power!=Link::LinkedDay && c.power!=Link::LinkedNight) || !c.routeStillValid) return cp::Gate::Unpowered;
    return c.recipeResourcesReady ? cp::Gate::Ready : cp::Gate::ResourceUnavailable;
}
struct ExtraCloth { bool picked=false, madeBandage=false; }; // from the Office pickup/receipt owner
enum class Result : unsigned char {
    Closed, Opened, Ready, Cancelled, HeldCancelConsumed, ReturnToTitleRequested, NeedBench,
    Unpowered, PowerUnknown, Unavailable, NeedMaterials, AlreadyMade, NoRoom, Crafted
};
inline Result map(cp::Result v) noexcept {
    switch(v) {
    case cp::Result::Closed:return Result::Closed; case cp::Result::Opened:return Result::Opened;
    case cp::Result::NeedBench:return Result::NeedBench; case cp::Result::Unpowered:return Result::Unpowered;
    case cp::Result::PowerUnknown:return Result::PowerUnknown; case cp::Result::NeedMaterials:return Result::NeedMaterials;
    case cp::Result::AlreadyMade:return Result::AlreadyMade; case cp::Result::Ready:return Result::Ready;
    case cp::Result::Crafted:return Result::Crafted; default:return Result::Unavailable;
    }
}
// The session owns only modal input. Quantities remain in the v2 inventory; there is no second persistent inventory.
class Session {
    bool open_ = false;
    cancel::EscapeLatch escape_{};
    static constexpr std::array<cells::Delta,3> exchange{{
        {cells::Item::Cloth,-static_cast<int>(cp::ClothNeeded)},
        {cells::Item::Pipe,-static_cast<int>(cp::PipeNeeded)},
        {cells::Item::Pack,static_cast<int>(cp::ProductCount)} }};
public:
    bool open() const noexcept { return open_; }
    void reset() noexcept { *this={}; }
    Result enter(const gear::Inventory& inventory, Context world) noexcept {
        cp::Panel panel;
        auto g=gate(world);
        if(g==cp::Gate::Ready && !inventory.ready_) g=cp::Gate::ResourceUnavailable;
        auto result=panel.enter(g); open_=panel.open(); return map(result);
    }
    Result input(gear::Inventory& inv, Context world, ExtraCloth extra, bool cancelPressed,
                 bool escapeHeld, bool escapePressed, bool confirmPressed) noexcept {
        auto key=escape_.update(escapeHeld,open_,escapePressed);
        if (key==cancel::Escape::ClosePanel || key==cancel::Escape::SwallowHeld) {
            open_=false;
            return key==cancel::Escape::ClosePanel?Result::Cancelled:Result::HeldCancelConsumed;
        }
        // Only a routing signal, never changes level or exits the process.
        if (key==cancel::Escape::ReturnTitle) { open_=false; return Result::ReturnToTitleRequested; }
        if (!open_) return Result::Closed;
        if (cancelPressed) { open_=false; return Result::Cancelled; }
        auto g=gate(world);
        if (g==cp::Gate::Ready && !inv.ready_) g=cp::Gate::ResourceUnavailable;
        cp::Panel panel;
        if (auto result=panel.enter(g); result!=cp::Result::Opened) { open_=false; return map(result); }
        if (!confirmPressed) return Result::Ready;

        const auto& owned=inv.owned_;
        cp::Receipt prior{extra.picked, extra.madeBandage, owned.count(cells::Item::Pack)==1, owned.worn};
        if (!prior.valid() || !panel.restore(prior)) return Result::Unavailable;
        (void)panel.enter(g); // restore intentionally closes the CP panel.
        if (prior.backpack) return map(panel.eligibility(g,{}));
        const auto cloth=owned.count(cells::Item::Cloth);
        const auto pipe=owned.count(cells::Item::Pipe);
        const unsigned unspentExtra=unsigned(extra.picked && !extra.madeBandage);
        if(cloth < unspentExtra) return Result::Unavailable;
        // These are already projected materials: do not count the second cloth twice.
        const cp::Inputs base{cloth-unspentExtra, pipe};
        if(auto r=panel.eligibility(g,base); r!=cp::Result::Ready) return map(r);
        if(!cells::fits(owned,exchange)) return Result::NoRoom;
        if(auto r=panel.craft(true,g,base); r!=cp::Result::Crafted) return map(r);
        // Reject inconsistent external histories rather than create a receipt CP215 cannot restore.
        if(!panel.capture().valid()) return Result::Unavailable;

        // Compute all item changes before publishing. The private CP215 panel receipt is temporary;
        // Available() projects BOTH real material debits and preserves unspent assets.
        auto next=owned;
        const auto net=panel.available(base);
        next.units[cells::index(cells::Item::Cloth)]=net.cloth;
        next.units[cells::index(cells::Item::Pipe)]=net.metalPipe;
        next.units[cells::index(cells::Item::Pack)]=panel.backpack();
        if(next.count(cells::Item::Cloth)+cp::ClothNeeded!=cloth ||
           next.count(cells::Item::Pipe)+cp::PipeNeeded!=pipe || next.worn ||
           !cells::project(next).ready) return Result::Unavailable;
        inv.owned_=next; // single game-thread commit. Gear/world-rule permissions unchanged.
        return Result::Crafted;
    }
};
}
