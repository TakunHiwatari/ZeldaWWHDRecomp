// SPDX-License-Identifier: MPL-2.0
// Item sets' runtime (item_loadouts.h has the rules): d-pad down read in the game's pad reads (VPADRead,
// or KPADReadEx in Pro Controller mode) as the play rules hand it on, the switch done at the next
// frame boundary, the game's sounds, the "1 / 2" mark by the HUD's X / Y / R icons (guest_hud.h) and the
// option.
//
// Option (setting itemLoadouts; WWHD_ITEM_LOADOUTS=0|1 wins): on by default on RedotOS, off elsewhere.
// The button is the Wii U's d-pad down, so it follows the controls mapping. An item button moved to d-pad
// down (Controls: Move to d-pad down) wins over the switch, as the play rules give it the input.
// WWHD_ITEM_LOADOUTS_LOG=1 logs each switch and refusal ("[sets] ...").
#include "item_loadouts.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <string>

#include "fast_forward.h"
#include "guest_addr.h"
#include "guest_hud.h"
#include "mods.h"
#include "play_context.h"
#include "runtime.h"
#include "story_block.h"
#include "story_store.h"
#include "../input.h"
#include "../input_map.h"
#include "../overlay/hostui.h"
#include "../overlay/overlay.h"
#include "../platform/redotos.h"

namespace mods {
namespace {
using namespace item_loadouts;
namespace hud = guestmods::hud;
constexpr const char* kOwner = "item-sets";

const uint32_t kSaveInfoPtr = GD(0x101F84DC);          // *this: the save base (dSv_info_c); + 0x20 dSv_player_c
const uint32_t kPlaySelect = GD(0x1046F0B0) + GI(0x5BBB);  // play mSelectItem (play_context.h kSelectItem)
const uint32_t kSeStartSystem = GC(0x025E1988);        // mDoAud_seStartSystem(id): a sound without a place
constexpr uint32_t kSoundSwitch = 0x0817;              // JA_SE_ITM_MENU_SET: the item screen putting an item on a button
constexpr uint32_t kSoundRefuse = 0x0883;              // JA_SE_ITEM_TARGET_OUT: the game's refusal

bool log_on() {
    static const bool on = [] {
        const char* e = getenv("WWHD_ITEM_LOADOUTS_LOG");
        return e && *e && *e != '0';
    }();
    return on;
}

// ---- the option ----
std::atomic<int> g_on{-1};
bool option() {
    int v = g_on.load(std::memory_order_relaxed);
    if (v >= 0) return v != 0;
    v = redotos::kBuild ? 1 : 0;
    std::string s;
    if (const char* e = getenv("WWHD_ITEM_LOADOUTS"); e && *e) v = atoi(e) != 0;
    else if (hostui::get("itemLoadouts", s) && !s.empty()) v = atoi(s.c_str()) != 0;
    g_on.store(v, std::memory_order_relaxed);
    return v != 0;
}

struct GuestMem {
    uint8_t u8(uint32_t a) const { return ld8(a); }
    void w8(uint32_t a, uint8_t v) { st8(a, v); }
};
bool guest(uint32_t p, uint32_t size) { return p >= mem::kMem2Start && p <= mem::kMem2End - size; }
uint32_t save_base() {
    const uint32_t info = ld32(kSaveInfoPtr);
    return guest(info, 0x800) ? info : 0;
}
// where the records live: the story area while the story system runs, else the reserved save bytes
struct Where {
    uint8_t* bytes = nullptr;
    unsigned records = 0;
    bool story = false;
};
Where where(uint32_t base) {
    Where w;
    if (story_store::ready() && story_store::area()) {
        w.bytes = story_store::area(), w.records = story_block::kAreaRecords, w.story = true;
    } else if (base) {
        w.bytes = mem::ptr(base + story_mail::kBookOffset), w.records = story_mail::kRecords;
    }
    return w;
}

// ---- state (the pad reads and the frame boundary, both on the game thread; VPAD and KPAD may differ) ----
std::mutex g_mu;
enum class Want { kNone, kSwitch, kRefuse };
Want g_want = Want::kNone;
bool g_down = false;
int g_mark = 0;          // the mark drawn now: 0 none, 1 or 2
uint32_t g_mark_alpha = 0;

void sound(Cpu* c, uint32_t id) {
    if (!c) return;
    Cpu call = *c;
    guest_call(&call, kSeStartSystem, {id});
}

// the "1 / 2" mark by the HUD's X / Y / R icons (TV, 1280 x 720 units); only once the save has used sets
constexpr float kMarkX = 1252, kMarkY = 86, kMarkR = 13;  // right of the R button
void draw_mark(int set, float alpha) {
    const uint32_t a = uint32_t(std::lround(std::clamp(alpha, 0.f, 1.f) * 255));
    if (set == g_mark && a == g_mark_alpha) return;
    g_mark = set, g_mark_alpha = a;
    auto& store = hud::store();
    if (!set || !a) {
        store.drop(kOwner);
        return;
    }
    const hud::Handle list = store.begin(kOwner, 0);
    if (!list) return;
    auto with_alpha = [a](uint32_t rgba) { return (rgba & 0xFFFFFF00u) | ((rgba & 0xFF) * a / 255); };
    hud::Command c;
    c.anchor = hud::Anchor::TopRight;
    c.kind = hud::Command::Circle, c.x = kMarkX, c.y = kMarkY, c.size = kMarkR, c.rgba = with_alpha(0x000000A0);
    store.append(kOwner, list, c);
    c.kind = hud::Command::CircleOutline, c.thickness = 2, c.rgba = with_alpha(set == 2 ? 0xFFD040FF : 0xFFFFFFC0);
    store.append(kOwner, list, c);
    c = hud::Command{};
    c.anchor = hud::Anchor::TopRight;
    c.kind = hud::Command::Text, c.text = set == 2 ? "2" : "1", c.size = 19;
    c.x = kMarkX - c.size * 0.25f, c.y = kMarkY - c.size * 0.5f;
    c.rgba = with_alpha(set == 2 ? 0xFFD040FF : 0xFFFFFFFF);
    store.append(kOwner, list, c);
    store.commit(kOwner, list);
}
}  // namespace

bool item_loadouts_on() { return option(); }
void set_item_loadouts_on(bool on) {
    g_on.store(on ? 1 : 0, std::memory_order_relaxed);
    if (!getenv("WWHD_ITEM_LOADOUTS")) hostui::set("itemLoadouts", on ? "1" : "0");
}

// ---- the pad reads (game thread) ----
void item_loadouts_pad(const input::PadState& p) {
    static std::mutex mu;
    static input_map::Mapping m;
    static uint32_t gen = ~0u;
    static const bool wanted = (play_context_want(true), true);
    (void)wanted;
    bool down = false;
    {
        std::lock_guard<std::mutex> lk(mu);
        if (const uint32_t g = input_map::generation(); g != gen) {
            m = input_map::current();
            gen = g;
        }
        // d-pad down as play hands it on: an input it shares with a game button presses that button only
        // (input_map::play_buttons; acting_virt 0: only L depends on it)
        if (option()) down = (input_map::play_buttons(m, p.buttons, true, 0) & input::kDown) != 0;
    }
    std::lock_guard<std::mutex> lk(g_mu);
    const bool pressed = down && !g_down;
    g_down = down;
    if (!pressed) return;
    // an enabled Jump anywhere or moon jump on the same input wins: the press is its own
    if ((jump_anywhere() && (p.virt & input::kVirtJump)) || (infinite(kMoonJump) && (p.virt & input::kVirtMoonJump))) return;
    if (overlay::blocks_input() || fast_forward_active()) return;
    const playctx::PlayContext ctx = play_context();
    const Gate g = gate(ctx, item_ring_open());
    if (log_on())
        LOG("[sets] d-pad down: %s (flags %05X, status %08X %08X, mode %08X, mesg %u/%u)",
            g == Gate::kSwitch ? "switch" : g == Gate::kRefuse ? "refuse" : "ignored", ctx.flags, ctx.player_status0,
            ctx.player_status1, ctx.mode_flags, ctx.mesg_status, ctx.scope_mesg_status);
    switch (g) {
    case Gate::kIgnore: break;
    case Gate::kRefuse: g_want = Want::kRefuse; break;
    case Gate::kSwitch: g_want = Want::kSwitch; break;
    }
}

// ---- the frame boundary (game thread, interp.cpp) ----
void item_loadouts_service(Cpu* c) {
    std::lock_guard<std::mutex> lk(g_mu);
    const uint32_t base = save_base();
    const Where w = where(base);
    if (w.bytes) {  // saves from 0.5.0-5/6 (item_loadouts::migrate)
        story_mail::Book book(w.bytes, w.records);
        if (migrate(book)) LOG("[sets] the item set's records moved to their new kind (saves from 0.5.0-5/6)");
    }
    const Want want = g_want;
    g_want = Want::kNone;
    if (want == Want::kRefuse) {
        sound(c, kSoundRefuse);
        if (log_on()) LOG("[sets] refused: an item is in use, or Link can't change items now");
    } else if (want == Want::kSwitch) {
        // (the play state may have changed since the read: check again)
        const Gate now = gate(play_context(), item_ring_open());
        GuestMem gm;
        Result r;
        if (now == Gate::kSwitch && base && w.bytes) r = switch_sets(gm, base + 0x20, kPlaySelect, w.bytes, w.records, w.story);
        if (r.ok) {
            sound(c, kSoundSwitch);
            LOG("[sets] set %d on X / Y / R: slots %02X %02X %02X (items %02X %02X %02X)%s", r.active, r.slots[0], r.slots[1],
                r.slots[2], ld8(kPlaySelect), ld8(kPlaySelect + 1), ld8(kPlaySelect + 2), w.story ? " (story area)" : "");
        } else if (now != Gate::kIgnore) {
            sound(c, kSoundRefuse);
            LOG("[sets] d-pad down: %s", now != Gate::kSwitch ? "refused (Link can't change items now)"
                                : !base          ? "no save loaded"
                                                 : "the save's record bytes hold data the port did not write: sets are off");
        }
    }
    // the mark: in play, while the game's HUD shows, once this save has switched
    int set = 0;
    if (option() && base && w.bytes) {
        story_mail::Book b(w.bytes, w.records);
        if (b.usable() && b.has(kRecordSet, kKeyActive) && play_context().has(playctx::kInPlay)) set = active_set(b);
    }
    draw_mark(set, set ? game_ui_hud_alpha() : 0.f);
}

void item_loadouts_reset() {
    std::lock_guard<std::mutex> lk(g_mu);
    g_want = Want::kNone;
    g_down = false;
}
}  // namespace mods
