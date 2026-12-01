// Item sets (mods/item_loadouts.h): switching X / Y / R between two sets on fixture save memory and a
// record book: the first switch (an empty set 2), switching back, items the save no longer has, bag
// slots, the book's two homes (the reserved bytes' 19 records, the story area's mod items and notebook
// with the HD buttons left alone), a full or foreign book (nothing written), and the play gate. No game files.
#include "mods/item_loadouts.h"

#include <cassert>
#include <cstdio>
#include <map>
#include <vector>

using namespace mods::item_loadouts;
namespace ir = mods::item_ring;
namespace pc = mods::playctx;

namespace {
struct Mem {
    std::map<uint32_t, uint8_t> b;
    uint8_t u8(uint32_t a) const {
        auto it = b.find(a);
        return it == b.end() ? 0 : it->second;
    }
    void w8(uint32_t a, uint8_t v) { b[a] = v; }
};
constexpr uint32_t kSave = 0x20000000, kPlay = 0x30000000;

// telescope, sail, Wind Waker, grappling hook, spoils bag, Deku Leaf, Picto Box, bait bag, bow, bombs, a
// bottle, delivery bag (a letter), hookshot; bow on X, Picto Box on Y, telescope on R
Mem fixture() {
    Mem m;
    const uint8_t inv[ir::kInventorySlots] = {0x20, 0x78, 0x22, 0x25, 0x24, 0xFF, 0x34, 0xFF, 0x23, 0xFF, 0xFF,
                                              0x2C, 0x27, 0x31, 0x50, 0xFF, 0xFF, 0xFF, 0x30, 0x2F, 0xFF};
    for (int i = 0; i < ir::kInventorySlots; i++) m.w8(kSave + ir::kSaveInventory + i, inv[i]);
    for (int i = 0; i < ir::kBags * ir::kBagSize; i++) m.w8(kSave + ir::kSaveBags + i, 0xFF);
    m.w8(kSave + ir::kSaveBags + 16 + 0, 0xA5);  // delivery: a letter
    const uint8_t sel[3] = {12, 8, 0};
    for (int i = 0; i < 3; i++) {
        m.w8(kSave + ir::kSaveSelect + i, sel[i]);
        m.w8(kPlay + i, inv[sel[i]]);
    }
    return m;
}
void buttons_are(const Mem& m, uint8_t x, uint8_t y, uint8_t r) {
    const uint8_t want[3] = {x, y, r};
    const ir::Save s = ir::read_save(m, kSave);
    for (int i = 0; i < 3; i++) {
        assert(m.u8(kSave + ir::kSaveSelect + i) == want[i]);
        assert(m.u8(kPlay + i) == (want[i] == kNone ? kNone : ir::item_at(s, want[i])));
    }
}
void put(Mem& m, int button, uint8_t slot) { assert(ir::equip(m, kSave, kPlay, button, slot)); }

void first_switch_and_back() {
    Mem m = fixture();
    std::vector<uint8_t> book(story_mail::kBookSize, 0);
    Result r = switch_sets(m, kSave, kPlay, book.data(), story_mail::kRecords, false);
    assert(r.ok && r.active == 2);
    buttons_are(m, kNone, kNone, kNone);  // set 2 starts empty
    story_mail::Book b(book.data());
    assert(active_set(b) == 2 && b.get(kRecordSet, kKeySlot + 0) == 12 && b.get(kRecordSet, kKeyItem + 0) == 0x27);
    // set 2: hookshot on X, bombs on R
    put(m, 0, 19);
    put(m, 2, 13);
    r = switch_sets(m, kSave, kPlay, book.data(), story_mail::kRecords, false);
    assert(r.ok && r.active == 1);
    buttons_are(m, 12, 8, 0);
    r = switch_sets(m, kSave, kPlay, book.data(), story_mail::kRecords, false);
    assert(r.ok && r.active == 2);
    buttons_are(m, 19, kNone, 13);
    assert(b.free_records() == story_mail::kRecords - 7);  // 3 slots, 3 items, the active set
}

void lost_items() {
    Mem m = fixture();
    std::vector<uint8_t> book(story_mail::kBookSize, 0);
    put(m, 1, 48);  // the letter on Y
    put(m, 2, 14);  // the bottle on R
    assert(switch_sets(m, kSave, kPlay, book.data(), story_mail::kRecords, false).ok);
    m.w8(kSave + ir::kSaveBags + 16, 0xFF);         // the letter is delivered
    m.w8(kSave + ir::kSaveInventory + 14, 0x51);    // the bottle now holds something else: still the bottle
    m.w8(kSave + ir::kSaveInventory + 12, 0xFF);    // (no bow any more)
    assert(switch_sets(m, kSave, kPlay, book.data(), story_mail::kRecords, false).ok);
    buttons_are(m, kNone, kNone, 14);
    // a bag slot holding another item than the stored one comes back empty too
    Mem n = fixture();
    std::vector<uint8_t> nb(story_mail::kBookSize, 0);
    put(n, 0, 48);
    assert(switch_sets(n, kSave, kPlay, nb.data(), story_mail::kRecords, false).ok);
    n.w8(kSave + ir::kSaveBags + 16, 0xA6);
    assert(switch_sets(n, kSave, kPlay, nb.data(), story_mail::kRecords, false).ok);
    buttons_are(n, kNone, 8, 0);
}

void refused_books() {
    Mem m = fixture();
    std::vector<uint8_t> foreign(story_mail::kBookSize, 0);
    foreign[0] = 0x12;  // not ours
    const Mem before = m;
    assert(!switch_sets(m, kSave, kPlay, foreign.data(), story_mail::kRecords, false).ok);
    assert(m.b == before.b && foreign[0] == 0x12);
    // a full book: nothing written, not even the records
    std::vector<uint8_t> full(story_mail::kBookSize, 0);
    story_mail::Book fb(full.data());
    for (unsigned i = 0; i < story_mail::kRecords - 2; i++) assert(fb.set(1, uint16_t(100 + i), 3));
    const std::vector<uint8_t> copy = full;
    assert(!switch_sets(m, kSave, kPlay, full.data(), story_mail::kRecords, false).ok);
    assert(full == copy && m.b == before.b);
}

void mod_items() {
    Mem m = fixture();
    std::vector<uint8_t> area(4 + 4 * 255, 0);
    story_mail::Book b(area.data(), 255);
    const uint16_t kKey = 0x4242, kOther = 0x1111;
    assert(b.set(story_items::kRecordItemButtons, kKey, 0x01 | 0x08));     // on X and the HD button 3
    assert(b.set(story_items::kRecordItemButtons, kOther, 0x10));          // only on HD button 4
    assert(b.set(story_items::kRecordNotebookButtons, story_items::kNotebookRecordKey, 0x04));  // notebook on R
    assert(b.set(story_mail::kRecordLetter, 7, 3));                        // someone else's record
    assert(switch_sets(m, kSave, kPlay, area.data(), 255, true).ok);
    assert(b.get(story_items::kRecordItemButtons, kKey) == 0x08 && b.get(kRecordSetItem, kKey) == 0x01);
    assert(b.get(story_items::kRecordItemButtons, kOther) == 0x10 && !b.has(kRecordSetItem, kOther));
    assert(!b.has(story_items::kRecordNotebookButtons, story_items::kNotebookRecordKey));
    assert(b.get(kRecordSetNotebook, story_items::kNotebookRecordKey) == 0x04);
    assert(b.get(story_mail::kRecordLetter, 7) == 3);
    // set 2: the notebook on Y; back to set 1
    assert(b.set(story_items::kRecordNotebookButtons, story_items::kNotebookRecordKey, 0x02));
    assert(switch_sets(m, kSave, kPlay, area.data(), 255, true).ok);
    assert(b.get(story_items::kRecordItemButtons, kKey) == 0x09 && !b.has(kRecordSetItem, kKey));
    assert(b.get(story_items::kRecordNotebookButtons, story_items::kNotebookRecordKey) == 0x04);
    assert(b.get(kRecordSetNotebook, story_items::kNotebookRecordKey) == 0x02);
    buttons_are(m, 12, 8, 0);
}

void old_records() {
    // 0.5.0-6 wrote kind 27 (now long names): ours move, a long name stays
    std::vector<uint8_t> book(story_mail::kBookSize, 0);
    story_mail::Book b(book.data());
    const uint8_t old = story_mail::kRecordItemSetOld;
    assert(b.set(old, kKeySlot + 0, 12) && b.set(old, kKeySlot + 1, 0xFF) && b.set(old, kKeySlot + 2, 0));
    assert(b.set(old, kKeyItem + 0, 0x27) && b.set(old, kKeyItem + 1, 0xFF) && b.set(old, kKeyItem + 2, 0x20));
    assert(b.set(old, kKeyActive, 2));
    assert(b.set(story_mail::kRecordItemSetModItemOld, 0x0105, 0b101) && b.set(story_mail::kRecordItemSetNotebookOld, 1, 0b010));
    assert(migrate(b) && !migrate(b));
    assert(!b.has(old, kKeyActive) && !b.has(old, kKeySlot + 0) && b.free_records() == story_mail::kRecords - 9);
    assert(!b.has(story_mail::kRecordAppearance, 0x0105) && b.get(kRecordSetItem, 0x0105) == 0b101);
    assert(!b.has(story_mail::kRecordItemSetNotebookOld, 1) && b.get(kRecordSetNotebook, 1) == 0b010);
    assert(active_set(b) == 2 && b.get(kRecordSet, kKeySlot + 0) == 12 && b.get(kRecordSet, kKeyItem + 2) == 0x20);
    Mem m = fixture();
    put(m, 0, kNone), put(m, 1, kNone), put(m, 2, kNone);
    assert(switch_sets(m, kSave, kPlay, book.data(), story_mail::kRecords, false).ok);
    buttons_are(m, 12, kNone, 0);  // set 1 back as 0.5.0-6 stored it
    std::vector<uint8_t> named(4 + 4 * 255, 0);
    story_mail::Book n(named.data(), 255);
    for (uint16_t i = 0; i < 20; i++) assert(n.set(old, i, uint8_t(0x40 + i)));
    assert(n.set(old, kKeyActive, 10));  // a 10-character name
    assert(!migrate(n) && n.get(old, kKeyActive) == 10 && n.get(old, 0) == 0x40);
}

void the_gate() {
    pc::PlayContext c;
    assert(gate(c, false) == Gate::kIgnore);  // not in play: title, menus, cutscenes
    c.flags = pc::kInGame | pc::kLink | pc::kInPlay;
    assert(gate(c, false) == Gate::kSwitch);
    assert(gate(c, true) == Gate::kRefuse);  // the item ring is open
    pc::PlayContext t = c;
    t.mesg_status = 1;
    assert(gate(t, false) == Gate::kIgnore);  // a talk
    for (uint32_t st0 : {pc::kSt0BowAim, pc::kSt0BoomerangWait, pc::kSt0Rope, pc::kSt0FirstPerson}) {
        pc::PlayContext a = c;
        a.player_status0 = st0;
        assert(gate(a, false) == Gate::kRefuse);
    }
    pc::PlayContext scope;  // the telescope as the game reports it: out of play, its zoom bar and text up
    scope.flags = pc::kInGame | pc::kLink | pc::kMessage | pc::kZoomBar;
    scope.player_status0 = pc::kSt0Telescope;
    scope.mesg_status = scope.scope_mesg_status = 0x11;
    assert(gate(scope, false) == Gate::kRefuse);
    scope.flags |= pc::kEvent;  // the same in a cutscene: L does nothing
    assert(gate(scope, false) == Gate::kIgnore);
    pc::PlayContext h = c;
    h.mode_flags = pc::kModeHookshot;
    assert(gate(h, false) == Gate::kRefuse);
    pc::PlayContext l = c;
    l.player_status1 = pc::kSt1LeafFly;
    assert(gate(l, false) == Gate::kRefuse);
    pc::PlayContext bomb = c;
    bomb.a_action = pc::kActThrow;  // a bomb in hand
    assert(gate(bomb, false) == Gate::kRefuse);
    pc::PlayContext held = c;
    held.item_in_hand = 0x27;  // the bow held but not drawn: the game's own item screen allows a change too
    assert(gate(held, false) == Gate::kSwitch);
}
}  // namespace

int main() {
    first_switch_and_back();
    lost_items();
    refused_books();
    mod_items();
    old_records();
    the_gate();
    std::puts("item_loadouts_test: ok");
    return 0;
}
