// SPDX-License-Identifier: MPL-2.0
/* Screens as nbt::ui Pages with a Custom card canvas (src/ui.hpp):
 * hero status card + large mode tiles + STOP on every screen, plain
 * English, OEM-style look, plain MDECK text header. Shared by the
 * car app (ui::Window) and the desktop simulator renderer
 * (ui::PageRenderer at 1440x540), so screenshots are the real UI.
 *
 * Navigation (src/main.cpp + nav rules in src/settings.hpp):
 * wheel scrolls focus, push chooses/edits, tilt adjusts a setting,
 * OPTION opens/closes Options, BACK goes back and exits from home.
 * Exit is also a visible home tile (STOP + hand-back first, like
 * every exit route). Toasts go in the canvas model's reserved
 * banner (hero card / status band), never the SDK page toast,
 * which overlays the STOP bar. Running shows an ACTIVE warning
 * plus the auto-stop lockout line. Not running, the hero shows
 * Ready only when the gate really passes; otherwise "Can't
 * start" plus the exact factual gate reason (raw gear/speed +
 * probe status, src/witness.hpp) - no park-warning banner and
 * no start-confirm dialog; STOP hand-back is
 * unchanged. */
#ifndef MDECK_MSTROBE_PAGES_HPP
#define MDECK_MSTROBE_PAGES_HPP
#include <stdio.h>
#include <string.h>
#include "mstrobe.h"
#include "settings.hpp"
#include "ui.hpp"
#include "nbt/ui/page.hpp"

namespace mdeck {
namespace mstrobe {

enum ItemAction {
  kActNone = 0, kActWigwag, kActPolice, kActCovert, kActManualPage,
  kActStop, kActGroup, kActHome, kActOptions, kActExit, kActSetting
};

struct AppState {
  ms_engine engine;
  ms_gate gate;
  ms_settings settings;
  int screen;
  int options_return;  // screen Options was opened from
  bool diag_available;
  char toast[96];
  char gate_reason[128];  // "" = gate passes; else exact reason line
  void init() {
    memset(&engine, 0, sizeof(engine));
    gate = MS_GATE_NO_WITNESS;
    settings = ms_settings_default();
    screen = kHome;
    options_return = kHome;
    diag_available = false;
    toast[0] = 0;
    gate_reason[0] = 0;
  }
};

inline const char* pattern_name(int p) {
  switch (p) {
    case MS_PAT_WIGWAG: return "Wigwag";
    case MS_PAT_POLICE: return "Police";
    case MS_PAT_COVERT: return "Covert";
    case MS_PAT_MANUAL: return "Manual";
    default: return "Off";
  }
}

struct View {
  nbt::ui::ItemList<24> items;
  int actions[24];
  int action_arg[24];
  nbt::ui::Custom custom;
  cards::Model model;
  cards::Hits hits;
  /* Touch rectangles are recorded by draw_cb and must survive
   * rebuilds: the renderer only redraws when custom.key changes,
   * so on a static screen draw_cb does not run again. Clearing
   * hits in build() left every tap hitting an empty list (the
   * car "not touchscreen" bug). Instead the rectangles are keyed
   * to the model they were drawn for (focus excluded: geometry
   * does not move with focus); hit_cb rejects taps when the
   * current model has not been drawn yet (stale screen). */
  uint32_t hits_key_drawn;
  uint32_t hits_key_pending;
  char status[64];
  char text[24][96];
  char sub[24][96];
  char pill[24][48];
  View() : hits_key_drawn(0), hits_key_pending(0) {
    memset(actions, 0, sizeof(actions));
  }

  static int draw_cb(void* ctx, const nbt::ui::DrawContext& where) {
    View* v = static_cast<View*>(ctx);
    cards::Canvas cv;
    cv.screen = where.screen; cv.c = &where.colors; cv.f = where.fonts;
    cv.L = where.left; cv.T = where.top; cv.R = where.right;
    cv.B = where.bottom; cv.W = where.right - where.left;
    cv.H = where.bottom - where.top; cv.focus = where.focus;
    cv.hits = &v->hits; cv.ok = true;
    const int rc = cv.draw(v->model);
    v->hits_key_drawn = v->hits_key_pending;
    return rc;
  }
  static int hit_cb(void* ctx, int x, int y) {
    View* v = static_cast<View*>(ctx);
    if (v->hits_key_drawn != v->hits_key_pending) return -1;
    return v->hits.at(x, y);
  }
  void add(const char* text_, int action, int arg, int icon, int tone,
           const char* sub_ = NULL, const char* pill_ = NULL) {
    const size_t i = items.count();
    if (i >= 24) return;
    snprintf(text[i], sizeof(text[i]), "%s", text_);
    snprintf(sub[i], sizeof(sub[i]), "%s", sub_ ? sub_ : "");
    snprintf(pill[i], sizeof(pill[i]), "%s", pill_ ? pill_ : "");
    items.add(text[i], nbt::ui::kItemEntry, pill_ ? pill[i] : NULL, 0);
    actions[i] = action; action_arg[i] = arg;
    cards::Tile& t = model.tiles[model.tile_count++];
    t.title = text[i];
    t.sub = sub[i][0] ? sub[i] : NULL;
    t.pill = pill[i][0] ? pill[i] : NULL;
    t.detail = NULL;
    t.icon = icon; t.tone = tone; t.dot = -1;
  }
  void mode(const char* name, int action, int pattern, int icon,
            const char* sub_, const AppState& s) {
    const bool running = s.engine.running == pattern;
    add(name, action, 0, icon, running ? cards::kActive : cards::kInfo,
        sub_,
        running ? "ACTIVE"
                : (s.settings.default_mode == pattern ? "Default" : NULL));
  }
  void stop_tile() {
    add("STOP", kActStop, 0, cards::kIconStop, cards::kDanger,
        "Hand everything back");
  }
  /* Status pill shared by the band screens (manual/options). */
  void band_pill(const AppState& s, bool running) {
    if (!s.diag_available) {
      snprintf(model.pill, sizeof(model.pill), "Not connected");
      model.pill_tone = cards::kBad;
    } else if (running) {
      snprintf(model.pill, sizeof(model.pill), "ACTIVE");
      model.pill_tone = cards::kWarn;
    } else if (s.gate_reason[0]) {
      snprintf(model.pill, sizeof(model.pill), "Can't start");
      model.pill_tone = cards::kBad;
    } else {
      snprintf(model.pill, sizeof(model.pill), "Ready");
      model.pill_tone = cards::kGood;
    }
  }

  /* focus is part of the Custom redraw key: without it a wheel
   * scroll changes focus but the canvas is not redrawn, so the
   * highlight appears stuck (car feedback). */
  void build(const AppState& s, nbt::ui::Page& p, size_t focus = 0) {
    items.clear();
    memset(actions, 0, sizeof(actions));
    model.init();
    /* hits intentionally NOT cleared here (see hits_key_* above);
     * Canvas::draw clears and re-records them when it runs. */
    p = nbt::ui::Page();
    p.items = &items;
    const ms_engine& e = s.engine;
    const ms_settings& set = s.settings;
    const bool running = e.running != MS_PAT_NONE;
    if (s.screen == kOptions) {
      p.title = "MDECK  OPTIONS";
      snprintf(status, sizeof(status), "Options");
      p.status = status;
      model.layout = cards::kLayoutManual;
      band_pill(s, running);
      snprintf(model.headline, sizeof(model.headline),
               "Wheel scrolls, push/tap changes, tilt adjusts, "
               "BACK returns. Saved at once.");
      char val[48];
      add("Default mode", kActSetting, kSetDefaultMode,
          cards::kIconWigwag, cards::kInfo,
          "Focused on open", pattern_name(set.default_mode));
      snprintf(val, sizeof(val), "%u ms", (unsigned)set.flash_ms);
      add("Flash rate", kActSetting, kSetFlashRate, cards::kIconBolt,
          cards::kInfo, "Wigwag step time", val);
      snprintf(val, sizeof(val), "%u%%", (unsigned)set.headlight_pct);
      add("Headlights", kActSetting, kSetHeadlights, cards::kIconLamp,
          cards::kInfo, "FLM high beam / DRL", val);
      add("Manual steady", kActSetting, kSetManualSteady,
          cards::kIconManual, cards::kInfo,
          set.manual_steady ? "Toggles stay on" : "Toggles blink",
          set.manual_steady ? "On" : "Off");
      stop_tile();
      add("Back", kActHome, 0, cards::kIconBack, cards::kNeutral,
          s.options_return == kManual ? "Manual" : "Patterns");
      add("Exit app", kActExit, 0, cards::kIconExit, cards::kBad,
          "Close MStrobe");
    } else if (s.screen == kManual) {
      p.title = "MDECK  MANUAL";
      snprintf(status, sizeof(status), "%s",
               running ? "Manual on"
                       : (s.gate_reason[0] ? "Can't start" : "Ready"));
      p.status = status;
      model.layout = cards::kLayoutManual;
      band_pill(s, running);
      if (!running && s.gate_reason[0])
        snprintf(model.headline, sizeof(model.headline), "%s",
                 s.gate_reason);
      else
        snprintf(model.headline, sizeof(model.headline),
                 "%s. Headlights %u%%.%s",
                 set.manual_steady ? "Steady toggles, never blink"
                                   : "Toggles blink at the flash rate",
                 (unsigned)set.headlight_pct,
                 running ? " Auto-stops if the car moves."
                         : " OPTION for settings.");
      static const char* names[5] = {"Front left", "Front right",
                                     "Rear left", "Rear right",
                                     "High beam"};
      char high_sub[48];
      snprintf(high_sub, sizeof(high_sub), "Both sides, %u%%",
               (unsigned)set.headlight_pct);
      const char* subs[5] = {"Indicator and mirror",
                             "Indicator and mirror", "Rear indicator",
                             "Rear indicator", high_sub};
      static const unsigned masks[4] = {MS_MASK_FL, MS_MASK_FR, MS_MASK_RL,
                                        MS_MASK_RR};
      for (int g = 0; g < 5; ++g) {
        const bool on = g == MS_GRP_HIGH
                            ? e.manual_high != 0
                            : (e.manual_mask & masks[g]) != 0;
        add(names[g], kActGroup, g, cards::kIconLamp,
            on ? cards::kActive : cards::kNeutral, subs[g],
            on ? "On" : "Off");
      }
      stop_tile();
      add("Back", kActHome, 0, cards::kIconBack, cards::kNeutral,
          "Patterns");
    } else {
      p.title = "MDECK  MSTROBE";
      snprintf(status, sizeof(status), "%s",
               running ? pattern_name(e.running)
                       : (s.gate_reason[0] ? "Can't start" : "Ready"));
      p.status = status;
      model.layout = cards::kLayoutModes;
      if (!s.diag_available) {
        snprintf(model.pill, sizeof(model.pill), "Not connected");
        model.pill_tone = cards::kBad;
        model.hero_icon = cards::kIconAlert;
        model.hero_icon_tone = cards::kBad;
        snprintf(model.headline, sizeof(model.headline), "Not connected");
        snprintf(model.sub, sizeof(model.sub),
                 "Diagnostic channel not granted.");
      } else if (running) {
        snprintf(model.pill, sizeof(model.pill), "ACTIVE");
        model.pill_tone = cards::kWarn;
        model.hero_icon = cards::kIconAlert;
        model.hero_icon_tone = cards::kWarn;
        snprintf(model.headline, sizeof(model.headline), "%s",
                 pattern_name(e.running));
        // Lockout info from the real gate (ms_tick auto-STOPs on
        // witness loss/movement); no raw gear/speed, no park text.
        snprintf(model.sub, sizeof(model.sub),
                 "Lights are on. Auto-stops if the car moves.");
      } else if (s.gate_reason[0]) {
        snprintf(model.pill, sizeof(model.pill), "Can't start");
        model.pill_tone = cards::kBad;
        model.hero_icon = cards::kIconAlert;
        model.hero_icon_tone = cards::kBad;
        snprintf(model.headline, sizeof(model.headline), "Can't start");
        snprintf(model.sub, sizeof(model.sub), "%s", s.gate_reason);
      } else {
        snprintf(model.pill, sizeof(model.pill), "Ready");
        model.pill_tone = cards::kGood;
        model.hero_icon = cards::kIconShield;
        model.hero_icon_tone = cards::kInfo;
        snprintf(model.headline, sizeof(model.headline), "Ready");
        snprintf(model.sub, sizeof(model.sub),
                 "Pick a pattern or open Options.");
      }
      snprintf(model.footer, sizeof(model.footer), "Flash %u ms - %u%%",
               (unsigned)set.flash_ms,
               (unsigned)set.headlight_pct);
      mode("Wigwag", kActWigwag, MS_PAT_WIGWAG, cards::kIconWigwag,
           "High beams and indicators, alternating", s);
      mode("Police", kActPolice, MS_PAT_POLICE, cards::kIconPolice,
           "Double flash with high beam", s);
      mode("Covert", kActCovert, MS_PAT_COVERT, cards::kIconCovert,
           "Daytime lights, slow and subtle", s);
      mode("Manual", kActManualPage, MS_PAT_MANUAL, cards::kIconManual,
           set.manual_steady ? "Steady toggles, one by one"
                             : "Blinking toggles, one by one",
           s);
      stop_tile();
      add("Options", kActOptions, 0, cards::kIconOptions, cards::kInfo,
          "Settings");
      add("Exit app", kActExit, 0, cards::kIconExit, cards::kBad,
          "Close app");
    }
    // Reserved-space toast (see ui.hpp); p.toast stays NULL so the
    // SDK overlay can never cover STOP/Back/Exit. Set before the
    // redraw key so a toast appearing/expiring repaints the canvas.
    if (s.toast[0]) {
      snprintf(model.toast, sizeof(model.toast), "%s", s.toast);
      model.toast_tone =
          (strstr(s.toast, "not") || strstr(s.toast, "Can't"))
              ? cards::kBad
              : (strstr(s.toast, "running") ? cards::kWarn
                                            : cards::kGood);
    }
    custom.draw = &View::draw_cb;
    custom.hit = &View::hit_cb;
    custom.context = this;
    hits_key_pending = cards::model_key(model);
    custom.key = hits_key_pending ^
                 (uint32_t)(focus + 1) * 2654435761u;
    if (!custom.key) custom.key = 1;
    p.custom = &custom;
  }
};

}  // namespace mstrobe
}  // namespace mdeck
#endif
