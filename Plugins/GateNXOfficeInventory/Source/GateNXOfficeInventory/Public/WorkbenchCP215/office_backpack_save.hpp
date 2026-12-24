#pragma once
#include <cstdint>
namespace office::bench::craft {
struct Receipt {
    bool extraPicked=false;
    bool extraBandage=false;
    bool backpack=false;
    bool equipped=false; // Only authorized v14 snapshots can persist this.
    constexpr bool valid()const noexcept{
        return (!equipped||backpack)&&(!(extraBandage||backpack)||extraPicked)&&!(extraBandage&&backpack);
    }
    constexpr bool paid(bool legacyCloth,bool legacyBandage,bool benchOwned,unsigned totalPipeTaken)const noexcept{
        return valid()&&(!backpack||(legacyCloth&&!legacyBandage&&benchOwned&&totalPipeTaken>=3u));
    }
    constexpr std::uint32_t bits()const noexcept {
        return unsigned(extraPicked)|(unsigned(extraBandage)<<1)|(unsigned(backpack)<<2)|(unsigned(equipped)<<3);
    }
    static constexpr Receipt unpack(std::uint32_t v) noexcept {
        return {bool(v&1u),bool(v&2u),bool(v&4u),bool(v&8u)};
    }
};
}
