// SPDX-License-Identifier: MPL-2.0
// Item sets (Controls > "D-pad down switches item sets"; RedotOS, on by default there): in play, d-pad
// down (free in play: the game never reads it there) switches the X, Y and R buttons between two sets of items. Set 1 is the game's own; the set that is away from the
// buttons is kept in the save as story_mail::Book records, so it is saved and loaded with the Quest
// Log and full save states carry it:
//   - in the story area (story_store.h) while the story system runs, else
//   - in the game's reserved save bytes (dSv_reserve_c, story_mail::kBookOffset, zero in a vanilla
//     save and unused by the game), in the same record form, which story_block::migrate moves into the
//     story area unchanged once a story mod is installed.
// Nothing is written before the first switch, so a save that never switches stays vanilla.
//
// Switching puts the stored set on the buttons as the game's item screen and the item ring do
// (item_ring::equip: the save's select items and the play's copy that Link's item use and the HUD
// read), and stores the set that was there. A stored item the save no longer has comes back as an empty
// button, the way the game treats its own buttons: an inventory slot stays while it holds an item (a
// bottle shows what it holds now), a bag slot only while it holds the same item (a traded delivery-bag
// item is gone). Mod items and the story notebook on X / Y / R (story_item_buttons.h, records 13 and
// 15) belong to a set too; the two HD buttons (3, 4) are left alone.
//
// Bart's decisions (2026-11-01): two sets; a switch in the middle of an item's use is refused (the
// game's "can't" sound), not queued; outside play (cutscenes, menus, talks) the button does nothing new;
// an enabled mod on the same input (Jump anywhere, the moon jump) wins over the switch. 2026-11-03: on
// d-pad down instead of L (first built on L, 0.5.0-5).
//
// Pure (no game, no host): item_loadouts_test runs it on fixture memory.
#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

#include "item_ring.h"
#include "play_context.h"
#include "story_items_core.h"
#include "story_mail_book.h"

namespace mods::item_loadouts {

using item_ring::kButtons;  // X, Y, R
using item_ring::kNone;
using item_ring::Save;

// ---- the records (story_mail_book.h's kind list names them) ----
inline constexpr uint8_t kRecordSet = story_mail::kRecordItemSet;              // the stored set's game items, the active set
inline constexpr uint8_t kRecordSetItem = story_mail::kRecordItemSetModItem;  // key item_key: bit b = on button b in the stored set
inline constexpr uint8_t kRecordSetNotebook = story_mail::kRecordItemSetNotebook;  // key 1: the same for the notebook
// kRecordSet keys: the stored set's button b as a slot number (kNone: empty) and the item it held then;
// the set on the buttons now (value 2: set 2; no record or 1: set 1)
inline constexpr uint16_t kKeySlot = 0x000, kKeyItem = 0x010, kKeyActive = 0x100;
inline constexpr uint8_t kLowButtons = (1u << kButtons) - 1;  // bits of X, Y, R in records 13 / 15

// 0.5.0-5/6 kept the records as kind 27, which upstream v0.5.1 gave to long names (story_mail_book.h):
// moves ours (their key kKeyActive holds 1 or 2; a long name's length there is always 9..16) to
// kRecordSet. True when anything moved.
inline bool migrate(story_mail::Book& b) {
    constexpr uint8_t kOld = story_mail::kRecordItemSetOld;
    if (!b.usable() || !b.has(kOld, kKeyActive)) return false;
    const uint8_t active = b.get(kOld, kKeyActive);
    if (active != 1 && active != 2) return false;  // a long name
    // a save from 0.5.0-5/6 (upstream's long names and Link's appearance came later): its kinds 27, 28 and 29 are
    // all the item sets' (28 = the stored set's mod items, 29 = its notebook; 28 is Link's appearance since v0.5.2)
    struct { uint8_t from, to; } const moves[] = {{kOld, kRecordSet},
                                                 {story_mail::kRecordItemSetModItemOld, kRecordSetItem},
                                                 {story_mail::kRecordItemSetNotebookOld, kRecordSetNotebook}};
    for (auto m : moves)
        for (bool again = true; again;) {
            again = false;
            for (unsigned r = 0; r < b.records(); r++) {
                if (b.record_kind(r) != m.from) continue;
                const uint16_t key = b.record_key(r);
                const uint8_t v = b.record_value(r);
                b.erase(m.from, key);  // (first: the old record's place takes the new one, so a full book still works)
                if (!b.has(m.to, key)) b.set(m.to, key, v);
                again = true;
                break;
            }
        }
    return true;
}

// ---- when the button may switch ----
enum class Gate { kIgnore, kRefuse, kSwitch };
// an item in use: an aim or a first-person item (the ring's rules), the boomerang in flight, the
// hookshot or the grappling hook out, something carried (a bomb, a pot)
inline bool item_busy(const playctx::PlayContext& c) {
    using namespace playctx;
    return (c.player_status0 & (kSt0BoomerangWait | kSt0Rope)) != 0 || (c.mode_flags & (kModeHookshot | kModeRope)) != 0 ||
           carrying(c);
}
inline Gate gate(const playctx::PlayContext& c, bool ring_open) {
    using namespace playctx;
    // the telescope and the Picto Box take Link out of play (their zoom bar and scope text count as a
    // message) but are an item in use all the same
    if (c.has(kLink) && !c.has(kEvent) && !c.has(kMenu) && (telescope(c) || picto_mode(c) || first_person(c) || aiming(c)))
        return Gate::kRefuse;
    if (!c.has(kInPlay) || !c.has(kLink) || talking(c)) return Gate::kIgnore;
    if (ring_open || !item_ring::eligible(c) || item_busy(c)) return Gate::kRefuse;
    return Gate::kSwitch;
}

// ---- the switch ----
// The set on the buttons now: 1 or 2
inline int active_set(const story_mail::Book& b) { return b.get(kRecordSet, kKeyActive) == 2 ? 2 : 1; }
// A stored button's slot as it comes back: kNone when the save no longer has its item
inline uint8_t restored_slot(const Save& s, uint8_t slot, uint8_t item_then) {
    if (slot == kNone) return kNone;
    const uint8_t now = item_ring::item_at(s, slot);
    if (now == kNone) return kNone;
    if (item_ring::bag_of_slot(slot) >= 0 && now != item_then) return kNone;
    return slot;
}

struct Result {
    bool ok = false;
    int active = 1;              // the set on the buttons afterwards
    uint8_t slots[kButtons]{};   // the buttons' slots afterwards
};
// Switches the sets. `book`: the record bytes (4 + 4 * records); `mod_items`: records 13 / 15 are in that
// book (the story area) and switch too. MemW: u8(addr), w8(addr, value). Nothing is written when it fails
// (the book is not ours, or full).
template <class MemW>
Result switch_sets(MemW& m, uint32_t save, uint32_t play_select, uint8_t* book, unsigned records, bool mod_items) {
    Result r;
    std::vector<uint8_t> copy(book, book + 4 + 4 * size_t(records));
    story_mail::Book b(copy.data(), records);
    if (!b.usable()) return r;
    const Save s = item_ring::read_save(m, save);
    uint8_t next[kButtons];
    for (int i = 0; i < kButtons; i++) {
        const uint16_t ks = uint16_t(kKeySlot + i), ki = uint16_t(kKeyItem + i);
        const uint8_t slot = b.has(kRecordSet, ks) ? b.get(kRecordSet, ks) : kNone;
        const uint8_t item = b.has(kRecordSet, ki) ? b.get(kRecordSet, ki) : kNone;
        next[i] = restored_slot(s, slot, item);
        for (int j = 0; j < i; j++)
            if (next[i] != kNone && next[j] == next[i]) next[i] = kNone;  // one slot on one button
    }
    for (int i = 0; i < kButtons; i++) {
        const uint8_t now = s.select[i];
        const uint8_t item = now == kNone ? kNone : item_ring::item_at(s, now);
        if (!b.set(kRecordSet, uint16_t(kKeySlot + i), now) || !b.set(kRecordSet, uint16_t(kKeyItem + i), item)) return r;
    }
    r.active = active_set(b) == 2 ? 1 : 2;
    if (!b.set(kRecordSet, kKeyActive, uint8_t(r.active))) return r;
    if (mod_items) {
        // records 13 <-> kRecordSetItem and 15 <-> kRecordSetNotebook: their X / Y / R bits change places
        auto swap_kinds = [&](uint8_t on_kind, uint8_t away_kind) {
            std::map<uint16_t, std::pair<uint8_t, uint8_t>> keys;  // key: {bits on the buttons, bits in the stored set}
            for (unsigned i = 0; i < b.records(); i++) {
                if (b.record_kind(i) == on_kind) keys[b.record_key(i)].first = b.record_value(i);
                else if (b.record_kind(i) == away_kind) keys[b.record_key(i)].second = b.record_value(i);
            }
            for (const auto& [key, v] : keys) b.erase(on_kind, key), b.erase(away_kind, key);
            for (const auto& [key, v] : keys) {
                const uint8_t on = uint8_t((v.first & ~kLowButtons) | (v.second & kLowButtons)), away = v.first & kLowButtons;
                if (on && !b.set(on_kind, key, on)) return false;
                if (away && !b.set(away_kind, key, away)) return false;
            }
            return true;
        };
        if (!swap_kinds(story_items::kRecordItemButtons, kRecordSetItem)) return r;
        if (!swap_kinds(story_items::kRecordNotebookButtons, kRecordSetNotebook)) return r;
    }
    std::memcpy(book, copy.data(), copy.size());
    for (int i = 0; i < kButtons; i++) {
        r.slots[i] = next[i];
        if (next[i] == s.select[i]) continue;
        m.w8(save + item_ring::kSaveSelect + i, next[i]);
        m.w8(play_select + i, next[i] == kNone ? kNone : item_ring::item_at(s, next[i]));
    }
    r.ok = true;
    return r;
}

}  // namespace mods::item_loadouts
