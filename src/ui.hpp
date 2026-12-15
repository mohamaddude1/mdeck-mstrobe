// SPDX-License-Identifier: MPL-2.0
/* Premium card UI drawn with the SDK Page Custom hook (nbt/ui/draw.hpp):
 * a hero status card plus large touch tiles, instead of the stock list.
 * Presentation only: items, focus slots and actions are the app's own;
 * this file only draws them and records their touch rectangles.
 * Based on the clear-codes / health copy; MStrobe adds the
 * Options/Exit icons and the STOP+Options+Exit bottom row.
 * Toasts are drawn by this canvas in reserved space (hero card on
 * home, status band on manual/options), never via the SDK page
 * toast: that overlay sits bottom-centre over the STOP bar. */
#ifndef MDECK_UI_CARDS_HPP
#define MDECK_UI_CARDS_HPP
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nbt/ui/draw.hpp"
#include "nbt/ui/renderer.hpp"

namespace mdeck {
namespace cards {

/* Design system: charcoal depth, off-white/slate type, blue,
 * amber, crimson. Thin bezels, restrained colour, no neon. */
static const uint32_t kBg = 0x0d1015, kCard = 0x12161d, kCardFocus = 0x18202b;
static const uint32_t kBezel = 0x262d37, kInk = 0xf3f4f6, kSlate = 0x8b949e;
static const uint32_t kMBlue = 0x0066b1, kAmber = 0xff5500, kCrimson = 0xe11d48;
/* Accent blues/red for header marks and active states. */
static const uint32_t kMLight = 0x4da3dd, kMDark = 0x0066b1, kMRed = 0xe11d48;

enum Tone { kNeutral = 0, kInfo, kGood, kWarn, kBad, kDanger, kActive };
enum Icon {
  kIconNone = 0, kIconScan, kIconList, kIconCheck, kIconPulse, kIconBolt,
  kIconAlert, kIconWigwag, kIconPolice, kIconCovert, kIconManual,
  kIconStop, kIconBack, kIconRescan, kIconHome, kIconLamp, kIconShield,
  kIconOptions, kIconExit
};
enum Layout {
  kLayoutHomeTiles = 0,  // hero + stacked action tiles (3)
  kLayoutHomeGrid,       // hero + 2x2 tiles (4)
  kLayoutModes,          // hero + 2x2 modes + STOP/Options/Exit row
  kLayoutList,           // summary band + 2-column ECU rows (windowed)
  kLayoutDetail,         // hero + action tiles + code chips (windowed)
  kLayoutWorking,        // hero progress + counts card + Cancel tile
  kLayoutSummary,        // hero + stat cards + action tile row
  kLayoutManual          // status band + corner cards + high + STOP/Back
};

static const int kMaxTiles = 48;

struct Tile {
  const char* title;
  const char* sub;
  const char* pill;    // right / bottom pill text, may be NULL
  const char* detail;  // list rows: muted middle text, may be NULL
  int icon;
  int tone;
  int dot;  // list rows: status dot tone, -1 none
};

struct Stat {
  char value[24];
  char label[32];
  int tone;
};

struct Model {
  int layout;
  // Hero card (or status band for list/manual).
  char pill[64];
  int pill_tone;
  char big[16];       // large digits (code font), "" for icon hero
  int big_tone;
  int hero_icon;
  int hero_icon_tone;
  char headline[128];
  char sub[192];
  char footer[128];
  char toast[96];  // reserved-space banner, never over a tile
  int toast_tone;
  Stat stats[3];
  int stat_count;
  // Summary stat cards (2x2) + secondary counts line.
  Stat cards[4];
  int card_count;
  char note[192];
  // Working.
  int progress;  // 0-100, -1 none
  // Detail: first `action_count` items are action tiles, rest code chips.
  int action_count;
  Tile tiles[kMaxTiles];
  int tile_count;
  void init() {
    memset(this, 0, sizeof(*this));
    progress = -1;
    for (int i = 0; i < kMaxTiles; ++i) tiles[i].dot = -1;
  }
};

struct Rect { int x, y, w, h, slot; };

/* Touch rectangles recorded by the last draw; hit() reads them. */
struct Hits {
  Rect rects[kMaxTiles];
  int count;
  void clear() { count = 0; }
  void add(int x, int y, int w, int h, int slot) {
    if (count >= kMaxTiles) return;
    rects[count].x = x; rects[count].y = y;
    rects[count].w = w; rects[count].h = h; rects[count].slot = slot;
    ++count;
  }
  int at(int x, int y) const {
    for (int i = count - 1; i >= 0; --i) {
      const Rect& r = rects[i];
      if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h)
        return r.slot;
    }
    return -1;
  }
};

/* FNV-1a over everything the model shows: the Custom redraw key. */
inline uint32_t hash_str(uint32_t h, const char* s) {
  if (!s) return h * 16777619u;
  while (*s) { h = (h ^ (uint8_t)*s++) * 16777619u; }
  return h;
}
inline uint32_t model_key(const Model& m) {
  uint32_t h = 2166136261u;
  h = (h ^ (uint32_t)(m.layout + 7)) * 16777619u;
  h = hash_str(h, m.pill); h = hash_str(h, m.big);
  h = hash_str(h, m.headline); h = hash_str(h, m.sub);
  h = hash_str(h, m.footer); h = hash_str(h, m.note);
  h = hash_str(h, m.toast);
  h = (h ^ (uint32_t)(m.toast_tone * 41 + 3)) * 16777619u;
  h = (h ^ (uint32_t)(m.progress + 3)) * 16777619u;
  h = (h ^ (uint32_t)(m.pill_tone * 31 + m.big_tone * 7 +
                      m.hero_icon * 131 + m.action_count)) * 16777619u;
  for (int i = 0; i < m.stat_count; ++i) {
    h = hash_str(h, m.stats[i].value); h = hash_str(h, m.stats[i].label);
  }
  for (int i = 0; i < m.card_count; ++i) {
    h = hash_str(h, m.cards[i].value); h = hash_str(h, m.cards[i].label);
  }
  for (int i = 0; i < m.tile_count; ++i) {
    h = hash_str(h, m.tiles[i].title); h = hash_str(h, m.tiles[i].sub);
    h = hash_str(h, m.tiles[i].pill); h = hash_str(h, m.tiles[i].detail);
    h = (h ^ (uint32_t)(m.tiles[i].icon * 17 + m.tiles[i].tone * 5 +
                        (m.tiles[i].dot + 1) * 101)) * 16777619u;
  }
  return h ? h : 1;
}

struct Canvas {
  lv_obj_t* screen;
  const nbt::ui::Palette* c;
  nbt::ui::Fonts f;
  int L, T, R, B, W, H;
  size_t focus;
  Hits* hits;
  bool ok;

  int S(int v) const {  // design units at canvas height 406 (1440x540)
    const int r = v * H / 406;
    return r < 1 ? 1 : r;
  }
  uint32_t tone_color(int tone) const {
    switch (tone) {
      case kInfo: case kGood: case kActive: return kMBlue;
      case kWarn: return kAmber;
      case kBad: case kDanger: return kCrimson;
      default: return kSlate;
    }
  }
  void box(int x, int y, int w, int h, uint32_t color, int radius) {
    if (w <= 0 || h <= 0) return;
    if (!nbt::ui::draw::box(screen, x, y, w, h, color, LV_OPA_COVER, radius))
      ok = false;
  }
  void text(const char* s, const lv_font_t* font, uint32_t color, int x,
            int y, int w) {
    if (!s || !s[0] || w <= 0) return;
    if (!nbt::ui::draw::label(screen, s, font, color, x, y, w)) ok = false;
  }
  int tw(const char* s, const lv_font_t* font) const {
    return s ? nbt::ui::draw::text_width(s, font) : 0;
  }
  void text_center(const char* s, const lv_font_t* font, uint32_t color,
                   int x, int y, int w) {
    const int width = tw(s, font);
    text(s, font, color, x + (w - width) / 2, y, width + 4);
  }
  void para(const char* s, const lv_font_t* font, uint32_t color, int x,
            int y, int w, int lines) {
    if (!s || !s[0]) return;
    if (!nbt::ui::draw::paragraph(screen, s, font, color, x, y, w, lines))
      ok = false;
  }

  /* A card: subtle border, layered fill, accent top edge on the hero.
   * Focused: bright accent outline, lighter fill, left accent bar. */
  void card(int x, int y, int w, int h, bool focused, int tone, int slot) {
    const int r = S(12);
    if (tone == kDanger) {
      if (focused) box(x - 2, y - 2, w + 4, h + 4, kInk, r + 2);
      box(x, y, w, h, kCrimson, r);
      box(x + 1, y + 1, w - 2, h - 2, 0xc91840, r - 1);
    } else if (focused) {
      box(x - 2, y - 2, w + 4, h + 4, kMBlue, r + 2);
      box(x, y, w, h, kCardFocus, r);
      box(x, y + S(16), 3, h - S(32), kMBlue, 1);
    } else {
      box(x, y, w, h, kBezel, r);
      box(x + 1, y + 1, w - 2, h - 2,
          tone == kActive ? 0x141c26 : kCard, r - 1);
      if (tone == kActive)
        box(x, y + S(16), 3, h - S(32), kMBlue, 1);
    }
    if (slot >= 0 && hits) hits->add(x, y, w, h, slot);
  }

  /* Status pill with a dot. Returns its width. */
  int pill(int x, int y, const char* s, int tone, bool dark_text) {
    if (!s || !s[0]) return 0;
    const int h = S(42);
    const int w = tw(s, f.line) + S(46);
    const uint32_t col = tone_color(tone);
    box(x, y, w, h, dark_text ? col : 0x171d26, h / 2);
    const int d = S(14);
    box(x + S(14), y + (h - d) / 2, d, d, dark_text ? kInk : col, d / 2);
    text(s, f.line, kInk, x + S(36),
         y + (h - lv_font_get_line_height(f.line)) / 2, w - S(38));
    return w;
  }
  int pill_width(const char* s) const {
    return s && s[0] ? tw(s, f.line) + S(46) : 0;
  }

  void ring(int cx, int cy, int d, uint32_t color, int width, int start,
            int end) {
    lv_obj_t* arc = lv_arc_create(screen);
    if (!arc) { ok = false; return; }
    lv_obj_remove_style_all(arc);
    lv_obj_set_pos(arc, cx - d / 2, cy - d / 2);
    lv_obj_set_size(arc, d, d);
    lv_arc_set_bg_angles(arc, 0, 0);
    lv_arc_set_angles(arc, start, end);
    lv_obj_set_style_arc_width(arc, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(color), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
  }
  /* Stepped diagonal stroke from (x0,y0) to (x1,y1), thickness t. */
  void diag(int x0, int y0, int x1, int y1, uint32_t color, int t) {
    const int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    const int dy = y1 > y0 ? y1 - y0 : y0 - y1;
    const int steps = (dx + dy) / 2 > 8 ? (dx + dy) / 2 : 8;
    for (int i = 0; i <= steps; ++i) {
      const int x = x0 + (x1 - x0) * i / steps;
      const int y = y0 + (y1 - y0) * i / steps;
      box(x - t / 2, y - t / 2, t, t, color, t / 2);
    }
  }

  /* Simple geometric line icon centred in a badge circle. */
  void icon_badge(int cx, int cy, int d, int icon, int tone, bool focused) {
    const uint32_t col = tone == kNeutral ? kInk : tone_color(tone);
    box(cx - d / 2, cy - d / 2, d, d, focused ? kMBlue : kBezel, d / 2);
    box(cx - d / 2 + 1, cy - d / 2 + 1, d - 2, d - 2,
        focused ? 0x14202e : 0x141922, d / 2);
    const int u = d * 5 / 16;      // icon half-extent (fills the badge)
    const int t = d / 12 < 4 ? 4 : d / 12;  // readable stroke
    switch (icon) {
      case kIconScan:
        ring(cx - u / 3, cy - u / 3, u * 3 / 2, col, t, 0, 360);
        diag(cx + u / 3, cy + u / 3, cx + u, cy + u, col, t + 1);
        box(cx - u / 3 - t / 2, cy - u / 3 - t / 2, t, t, col, t / 2);
        break;
      case kIconList:
        for (int i = -1; i <= 1; ++i) {
          box(cx - u, cy + i * u - t / 2, t + 2, t + 2, col, (t + 2) / 2);
          box(cx - u / 2, cy + i * u - t / 2, u * 3 / 2, t, col, t / 2);
        }
        break;
      case kIconCheck:
        diag(cx - u, cy, cx - u / 3, cy + u * 2 / 3, col, t + 1);
        diag(cx - u / 3, cy + u * 2 / 3, cx + u, cy - u * 2 / 3, col, t + 1);
        break;
      case kIconPulse:
        box(cx - u, cy - t / 2, u / 2, t, col, t / 2);
        diag(cx - u / 2, cy, cx - u / 6, cy - u, col, t);
        diag(cx - u / 6, cy - u, cx + u / 4, cy + u * 3 / 4, col, t);
        diag(cx + u / 4, cy + u * 3 / 4, cx + u / 2, cy, col, t);
        box(cx + u / 2, cy - t / 2, u / 2, t, col, t / 2);
        break;
      case kIconBolt:
        diag(cx + u / 3, cy - u, cx - u / 3, cy + u / 6, col, t + 2);
        diag(cx - u / 3, cy + u / 6, cx + u / 6, cy + u / 6, col, t + 1);
        diag(cx + u / 6, cy + u / 6, cx - u / 3, cy + u, col, t + 2);
        break;
      case kIconAlert:
        ring(cx, cy, u * 2, col, t, 0, 360);
        box(cx - t / 2, cy - u / 2, t, u * 3 / 4, col, t / 2);
        box(cx - t / 2, cy + u / 2, t + 1, t + 1, col, (t + 1) / 2);
        break;
      case kIconWigwag: {  // two lit lamps, short rays outward
        const int lx = cx - u / 2, rx = cx + u / 2;
        const int r = t * 2, rt = t * 2 / 3 < 3 ? 3 : t * 2 / 3;
        diag(lx - r, cy - r / 2, cx - u, cy - u * 3 / 5, col, rt);
        diag(lx - r, cy + r / 2, cx - u, cy + u * 3 / 5, col, rt);
        diag(rx + r, cy - r / 2, cx + u, cy - u * 3 / 5, col, rt);
        diag(rx + r, cy + r / 2, cx + u, cy + u * 3 / 5, col, rt);
        box(lx - r, cy - r, r * 2, r * 2, col, r);
        box(rx - r, cy - r, r * 2, r * 2, col, r);
        break;
      }
      case kIconLamp:  // one headlamp bucket, beam to the right
        ring(cx - u / 4, cy, u * 3 / 2, col, t, 90, 270);
        box(cx - u / 4 - t / 2, cy - u * 3 / 4, t, u * 3 / 2, col, t / 2);
        box(cx - u / 4 - t, cy - t, t * 2, t * 2, col, t);
        diag(cx + u / 4, cy - u / 2, cx + u, cy - u * 3 / 4, col, t);
        box(cx + u / 4, cy - t / 2, u * 3 / 4, t, col, t / 2);
        diag(cx + u / 4, cy + u / 2, cx + u, cy + u * 3 / 4, col, t);
        break;
      case kIconPolice:
        ring(cx, cy + u / 3, u * 3 / 2, col, t, 180, 360);
        box(cx - u, cy + u / 2, u * 2, t + 1, col, t / 2);
        box(cx - t / 2, cy - u / 3, t, u / 2, col, t / 2);
        diag(cx - u, cy - u, cx - u * 2 / 3, cy - u / 2, col, t);
        diag(cx + u, cy - u, cx + u * 2 / 3, cy - u / 2, col, t);
        diag(cx, cy - u, cx, cy - u * 2 / 3, col, t);
        break;
      case kIconCovert:
        box(cx - u * 3 / 4, cy - u * 3 / 4, u * 3 / 2, u * 3 / 2, col,
            u * 3 / 4);
        box(cx - u / 4, cy - u, u * 3 / 2, u * 3 / 2,
            focused ? 0x14202e : 0x141922, u * 3 / 4);
        break;
      case kIconManual:  // toggle sliders, chunky knobs
        for (int i = -1; i <= 1; ++i) {
          box(cx - u, cy + i * u * 3 / 4 - t / 2, u * 2, t, col, t / 2);
          const int kx = cx + (i == 0 ? u / 2 : -u / 2);
          const int kr = t + t / 2;
          box(kx - kr, cy + i * u * 3 / 4 - kr, kr * 2, kr * 2, col, kr);
        }
        break;
      case kIconStop:  // solid sign with a thick bar
        box(cx - u, cy - u, u * 2, u * 2, col, u / 2);
        box(cx - u * 3 / 5, cy - t * 3 / 4, u * 6 / 5, t * 3 / 2,
            kCrimson, t / 2);
        break;
      case kIconBack:
        diag(cx + u / 2, cy - u, cx - u / 2, cy, col, t + 1);
        diag(cx - u / 2, cy, cx + u / 2, cy + u, col, t + 1);
        break;
      case kIconRescan:
        ring(cx, cy, u * 3 / 2, col, t, 40, 340);
        diag(cx + u * 3 / 4, cy - u / 2, cx + u / 4, cy - u / 2, col, t + 1);
        diag(cx + u * 3 / 4, cy - u / 2, cx + u * 3 / 4, cy, col, t + 1);
        break;
      case kIconHome:
        diag(cx - u, cy, cx, cy - u, col, t + 1);
        diag(cx, cy - u, cx + u, cy, col, t + 1);
        box(cx - u * 2 / 3, cy, t, u, col, t / 2);
        box(cx + u * 2 / 3 - t, cy, t, u, col, t / 2);
        box(cx - u * 2 / 3, cy + u - t, u * 4 / 3, t, col, t / 2);
        break;
      case kIconOptions: {  // gear: ring, 8 teeth, hub
        ring(cx, cy, u * 5 / 4, col, t + 1, 0, 360);
        const int a = u * 5 / 8, b = u;
        box(cx - t / 2, cy - b, t, b - a, col, t / 2);
        box(cx - t / 2, cy + a, t, b - a, col, t / 2);
        box(cx - b, cy - t / 2, b - a, t, col, t / 2);
        box(cx + a, cy - t / 2, b - a, t, col, t / 2);
        const int d1 = a * 7 / 10, d2 = b * 7 / 10;
        diag(cx - d2, cy - d2, cx - d1, cy - d1, col, t);
        diag(cx + d1, cy - d1, cx + d2, cy - d2, col, t);
        diag(cx - d2, cy + d2, cx - d1, cy + d1, col, t);
        diag(cx + d1, cy + d1, cx + d2, cy + d2, col, t);
        box(cx - t / 2, cy - t / 2, t, t, col, t / 2);
        break;
      }
      case kIconExit:  // door frame + arrow out
        box(cx - u, cy - u, t, u * 2, col, t / 2);
        box(cx - u, cy - u, u, t, col, t / 2);
        box(cx - u, cy + u - t, u, t, col, t / 2);
        diag(cx - u / 4, cy, cx + u, cy, col, t + 1);
        diag(cx + u / 3, cy - u * 2 / 3, cx + u, cy, col, t);
        diag(cx + u / 3, cy + u * 2 / 3, cx + u, cy, col, t);
        break;
      case kIconShield:
        box(cx - u * 2 / 3, cy - u, u * 4 / 3, t, col, t / 2);
        diag(cx - u * 2 / 3, cy - u, cx - u * 2 / 3, cy + u / 3, col, t);
        diag(cx + u * 2 / 3, cy - u, cx + u * 2 / 3, cy + u / 3, col, t);
        diag(cx - u * 2 / 3, cy + u / 3, cx, cy + u, col, t);
        diag(cx + u * 2 / 3, cy + u / 3, cx, cy + u, col, t);
        diag(cx - u / 3, cy - u / 6, cx - u / 8, cy + u / 6, col, t);
        diag(cx - u / 8, cy + u / 6, cx + u / 3, cy - u / 2, col, t);
        break;
      default:
        box(cx - t, cy - t, t * 2, t * 2, col, t);
        break;
    }
  }

  void chevron(int x, int cy, bool focused) {
    const uint32_t col = focused ? kInk : 0x59636f;
    const int u = S(13), t = S(5);
    diag(x - u / 2, cy - u, x + u / 2, cy, col, t);
    diag(x + u / 2, cy, x - u / 2, cy + u, col, t);
  }

  /* Toast banner in reserved space only: filled, accent edge,
   * text wrapped inside the banner. Callers place it where no
   * tile lives (hero card / status band), so it can never cover
   * STOP or any control, and tiles never move when it appears. */
  void toast_banner(const Model& m, int x, int y, int w, int h,
                    bool fit_text = false) {
    if (!m.toast[0]) return;
    if (fit_text) {
      const int need = tw(m.toast, f.line) + S(56);
      if (need < w) w = need;
    }
    const uint32_t col = tone_color(m.toast_tone);
    box(x, y, w, h, col, S(10));
    box(x + 1, y + 1, w - 2, h - 2, 0x161c25, S(9));
    box(x, y + S(8), S(6), h - S(16), col, S(3));
    const int lh = lv_font_get_line_height(f.line);
    int lines = h / lh;
    if (lines > 2) lines = 2;
    if (lines < 1) lines = 1;
    // Centre a 1-line toast; a long one wraps to 2 lines.
    const int used = tw(m.toast, f.line) > w - S(40) && lines > 1
                         ? 2 * lh : lh;
    para(m.toast, f.line, kInk, x + S(20),
         y + (h - used) / 2 - S(2), w - S(36), lines);
  }

  /* Hero status card. */
  void hero(const Model& m, int x, int y, int w, int h) {
    card(x, y, w, h, false, kNeutral, -1);
    box(x + S(24), y, w - S(48), 2, tone_color(m.pill_tone), 1);
    const int pad = S(24);
    int cy = y + S(16);
    pill(x + pad, cy, m.pill, m.pill_tone, m.pill_tone != kNeutral);
    cy += S(50);
    if (m.big[0]) {
      text(m.big, f.code,
           tone_color(m.big_tone) == kSlate ? kInk : tone_color(m.big_tone),
           x + pad - S(4), cy - S(12), w - 2 * pad);
      cy += lv_font_get_line_height(f.code) - S(8);
    } else if (m.hero_icon != kIconNone) {
      const int d = S(64);
      icon_badge(x + pad + d / 2, cy + d / 2, d, m.hero_icon,
                 m.hero_icon_tone, false);
      cy += d + S(8);
    }
    if (m.headline[0]) {
      const lv_font_t* hf =
          (m.big[0] || tw(m.headline, f.title) > w - 2 * pad) ? f.item
                                                              : f.title;
      text(m.headline, hf, kInk, x + pad, cy, w - 2 * pad);
      cy += lv_font_get_line_height(hf) + S(4);
    }
    const int footer_h =
        (m.footer[0] && !m.stat_count) ? lv_font_get_line_height(f.line) : 0;
    const int stats_y =
        m.stat_count ? y + h - S(20) - footer_h - S(74) : y + h;
    // Reserved toast slot above the footer, inside the hero card:
    // always the same place, over no tile, STOP stays clear.
    const int toast_h = m.toast[0] ? S(68) : 0;
    const int toast_y = y + h - S(18) - footer_h -
                        (footer_h ? S(10) : 0) - toast_h;
    if (m.sub[0]) {
      const int limit = m.toast[0] ? toast_y - S(10)
                                   : stats_y - S(16);
      int lines = (limit - cy) / lv_font_get_line_height(f.line);
      if (lines > 3) lines = 3;
      if (lines >= 1) para(m.sub, f.line, kSlate, x + pad, cy, w - 2 * pad,
                           lines);
    }
    if (toast_h) toast_banner(m, x + pad, toast_y, w - 2 * pad, toast_h);
    if (m.stat_count > 0) {
      box(x + pad, stats_y - S(14), w - 2 * pad, 1, kBezel, 0);
      const int col_w = (w - 2 * pad) / m.stat_count;
      for (int i = 0; i < m.stat_count; ++i) {
        const int sx = x + pad + i * col_w;
        text(m.stats[i].value, f.item, tone_color(m.stats[i].tone), sx,
             stats_y, col_w - S(4));
        text(m.stats[i].label, f.line, kSlate, sx,
             stats_y + lv_font_get_line_height(f.item) + S(2),
             col_w - S(2));
      }
    }
    if (footer_h)
      text(m.footer, f.line, 0x6b7480, x + pad, y + h - S(20) - footer_h,
           w - 2 * pad);
  }

  /* Big horizontal action tile: icon, title, subtitle, pill, chevron. */
  void action_tile(const Tile& t, int slot, int x, int y, int w, int h) {
    const bool focused = (int)focus == slot;
    card(x, y, w, h, focused, t.tone, slot);
    // Icon fills the row height (was h-36: a 38px glyph in 74px rows).
    int d = h - S(18);
    if (d > S(72)) d = S(72);
    const bool narrow = w < S(400);  // home Options/Exit tiles
    if (narrow && d > S(54)) d = S(54);  // leave room for the title
    const int pad = w < S(560) ? S(16) : S(26);
    const int badge_tone = t.tone == kDanger ? kNeutral : t.tone;
    icon_badge(x + pad + d / 2, y + h / 2, d, t.icon, badge_tone, focused);
    const int tx = x + pad + d + (narrow ? S(12) : S(16));
    const int pill_w = w < S(560) ? 0 : pill_width(t.pill);
    // No chevron on the home STOP tile: its sub needs the width.
    const bool chev = w >= S(340) && !(t.tone == kDanger && w < S(560));
    const int text_w = x + w - tx -
                       (pill_w ? pill_w + S(64) : (chev ? S(52) : S(14)));
    const bool has_sub = t.sub && t.sub[0] && h >= 70;
    const int title_h = lv_font_get_line_height(f.item);
    // Compact tiles (74-76 px manual/options rows): no title/sub gap,
    // else the subtitle descenders cross the tile's bottom border.
    const int gap = h < S(88) ? 0 : S(4);
    const int block = title_h + (has_sub ? lv_font_get_line_height(f.line) +
                                               gap : 0);
    int ty = y + (h - block) / 2;
    // Tight tile: label heights exclude descenders, so centreing
    // pushes them over the border; sit the block at the top.
    if (block + S(10) >= h) ty = y + 1;
    if (ty < y + 1) ty = y + 1;
    text(t.title, f.item, kInk, tx, ty, text_w);
    if (has_sub) {
      ty += title_h + gap;
      text(t.sub, f.line, t.tone == kDanger ? 0xf6c9d4 : kSlate, tx, ty,
           text_w);
    }
    if (pill_w)
      pill(x + w - pill_w - S(52), y + (h - S(42)) / 2, t.pill,
           t.tone == kDanger ? kNeutral : t.tone, false);
    if (chev) chevron(x + w - S(30), y + h / 2, focused);
  }

  /* Grid tile: icon top-left, title, subtitle, pill bottom-left. */
  void grid_tile(const Tile& t, int slot, int x, int y, int w, int h) {
    const bool focused = (int)focus == slot;
    card(x, y, w, h, focused, t.tone, slot);
    const int pad = S(24);
    const int d = S(84);
    icon_badge(x + pad + d / 2, y + pad + d / 2, d, t.icon, t.tone, focused);
    if (t.pill && t.pill[0]) {
      const int pw = pill_width(t.pill);
      pill(x + w - pad - pw, y + pad + S(8), t.pill, t.tone, false);
    }
    int ty = y + pad + d + S(14);
    text(t.title, f.item, kInk, x + pad, ty, w - 2 * pad);
    ty += lv_font_get_line_height(f.item) + S(2);
    if (t.sub && t.sub[0])
      para(t.sub, f.line, kSlate, x + pad, ty, w - 2 * pad, 2);
    chevron(x + w - S(30), y + h - S(34), focused);
  }

  /* Compact mode tile (2x2 beside hero): icon left, title + sub. */
  void mode_tile(const Tile& t, int slot, int x, int y, int w, int h) {
    const bool focused = (int)focus == slot;
    card(x, y, w, h, focused, t.tone, slot);
    const int d = S(92);
    icon_badge(x + S(22) + d / 2, y + h / 2 - S(8), d, t.icon, t.tone,
               focused);
    const int tx = x + S(22) + d + S(18);
    text(t.title, f.item, kInk, tx, y + S(24), w - (tx - x) - S(20));
    if (t.sub && t.sub[0])
      para(t.sub, f.line, kSlate, tx,
           y + S(24) + lv_font_get_line_height(f.item) + S(2),
           w - (tx - x) - S(20), 2);
    if (t.pill && t.pill[0]) {
      const int pw = pill_width(t.pill);
      pill(x + w - pw - S(18), y + S(16), t.pill,
           t.tone == kActive ? kWarn : kInfo, true);
    }
  }

  void stat_card(const Stat& s, int x, int y, int w, int h) {
    card(x, y, w, h, false, kNeutral, -1);
    const int pad = S(24);
    text(s.value, f.title, tone_color(s.tone), x + pad, y + S(16),
         w - 2 * pad);
    text(s.label, f.line, kSlate, x + pad,
         y + S(16) + lv_font_get_line_height(f.title) + S(2), w - 2 * pad);
  }


  /* Original MDeck header mark: a two-tone underline bar beneath the
   * plain-text "MDECK" wordmark in the page title (src/pages.hpp).
   * Drawn geometry only; no third-party logo or bitmap. */
  void header_mark() {
    box(62, 68, 74, 4, kAmber, 2);
    box(140, 68, 34, 4, kMBlue, 2);
  }
  int draw(const Model& m) {
    ok = true;
    // Charcoal ground with a soft radial lift behind the content.
    box(0, T - S(6), L + W + S(64), H + S(38), kBg, 0);
    box(0, T - S(6), L + W + S(64), S(120), 0x0f1319, 0);
    header_mark();
    if (hits) hits->clear();
    const int g = S(16);
    const int hero_w = W * 30 / 100;
    switch (m.layout) {
      case kLayoutHomeTiles: {
        hero(m, L, T, hero_w, H);
        const int x = L + hero_w + g, w = R - x;
        const int n = m.tile_count;
        const int th = (H - (n - 1) * g) / n;
        for (int i = 0; i < n; ++i)
          action_tile(m.tiles[i], i, x, T + i * (th + g), w, th);
        break;
      }
      case kLayoutHomeGrid: {
        hero(m, L, T, hero_w, H);
        const int x = L + hero_w + g, w = R - x;
        const int tw_ = (w - g) / 2, th = (H - g) / 2;
        for (int i = 0; i < m.tile_count && i < 4; ++i)
          grid_tile(m.tiles[i], i, x + (i % 2) * (tw_ + g),
                    T + (i / 2) * (th + g), tw_, th);
        break;
      }
      case kLayoutModes: {
        hero(m, L, T, W * 27 / 100, H);
        const int x = L + W * 27 / 100 + g, w = R - x;
        const int stop_h = S(84);
        const int grid_h = H - stop_h - g;
        const int tw_ = (w - g) / 2, th = (grid_h - g) / 2;
        for (int i = 0; i < 4 && i < m.tile_count; ++i)
          mode_tile(m.tiles[i], i, x + (i % 2) * (tw_ + g),
                    T + (i / 2) * (th + g), tw_, th);
        if (m.tile_count > 6) {  // STOP wide + Options + Exit, all visible
          const int stop_w = w * 46 / 100;
          const int side_w = (w - stop_w - 2 * g) / 2;
          action_tile(m.tiles[4], 4, x, T + grid_h + g, stop_w, stop_h);
          action_tile(m.tiles[5], 5, x + stop_w + g, T + grid_h + g,
                      side_w, stop_h);
          action_tile(m.tiles[6], 6, x + stop_w + 2 * g + side_w,
                      T + grid_h + g, w - stop_w - 2 * g - side_w, stop_h);
        } else if (m.tile_count > 5) {
          action_tile(m.tiles[4], 4, x, T + grid_h + g,
                      w * 2 / 3 - g / 2, stop_h);
          action_tile(m.tiles[5], 5, x + w * 2 / 3 + g / 2,
                      T + grid_h + g, w - w * 2 / 3 - g / 2, stop_h);
        } else if (m.tile_count > 4) {
          action_tile(m.tiles[4], 4, x, T + grid_h + g, w, stop_h);
        }
        break;
      }
      case kLayoutList: {
        // Summary band: headline left, pill right.
        const int band = S(52);
        text(m.headline, f.item, kInk, L + S(4), T + S(2),
             W * 55 / 100);
        if (m.pill[0]) {
          const int pw = pill_width(m.pill);
          pill(R - pw, T + S(4), m.pill, m.pill_tone,
               m.pill_tone != kNeutral);
        }
        const int gy = T + band + S(8);
        const int cols = 2, rows = 6, per = cols * rows;
        const int row_g = S(8);
        const int rh = (B - gy - (rows - 1) * row_g) / rows;
        const int cw = (W - g) / cols;
        int start = 0;
        if ((int)focus >= per) start = ((int)focus / per) * per;
        if (start + per > m.tile_count && m.tile_count > per)
          start = m.tile_count - per;
        for (int v = 0; v < per; ++v) {
          const int i = start + v;
          if (i >= m.tile_count) break;
          const Tile& t = m.tiles[i];
          const int x = L + (v % cols) * (cw + g);
          const int y = gy + (v / cols) * (rh + row_g);
          const bool focused = (int)focus == i;
          card(x, y, cw, rh, focused, kNeutral, i);
          int tx = x + S(22);
          if (t.dot >= 0) {
            const int d = S(16);
            box(tx, y + (rh - d) / 2, d, d, tone_color(t.dot), d / 2);
            tx += d + S(16);
          }
          const int pw = pill_width(t.pill);
          const int detail_w = t.detail ? tw(t.detail, f.line) + S(18) : 0;
          text(t.title, f.line, kInk, tx,
               y + (rh - lv_font_get_line_height(f.line)) / 2,
               x + cw - tx - pw - detail_w - S(36));
          if (t.detail)
            text(t.detail, f.line, 0x6b7480, x + cw - pw - detail_w - S(28),
                 y + (rh - lv_font_get_line_height(f.line)) / 2, detail_w);
          if (pw)
            pill(x + cw - pw - S(14), y + (rh - S(42)) / 2, t.pill,
                 t.tone, false);
        }
        // Page dots when the list windows.
        if (m.tile_count > per) {
          const int pages = (m.tile_count + per - 1) / per;
          const int cur = start / per;
          for (int i = 0; i < pages; ++i) {
            const int d = S(10);
            box(L + W / 2 - pages * S(22) / 2 + i * S(22), T + S(20), d, d,
                i == cur ? c->accent : kBezel, d / 2);
          }
        }
        break;
      }
      case kLayoutDetail: {
        hero(m, L, T, hero_w, H);
        const int x = L + hero_w + g, w = R - x;
        const int act_h = S(104);
        const int na = m.action_count;
        if (na > 0) {
          const int tw_ = (w - (na - 1) * g) / na;
          for (int i = 0; i < na; ++i)
            action_tile(m.tiles[i], i, x + i * (tw_ + g), T, tw_, act_h);
        }
        const int gy = T + act_h + g;
        const int codes = m.tile_count - na;
        if (codes <= 0) {
          card(x, gy, w, B - gy, false, kNeutral, -1);
          icon_badge(x + S(70), gy + (B - gy) / 2, S(84), kIconCheck,
                     kGood, false);
          text("No fault codes stored", f.item,
               kInk, x + S(140),
               gy + (B - gy) / 2 - lv_font_get_line_height(f.item) / 2,
               w - S(170));
        } else {
          card(x, gy, w, B - gy, false, kNeutral, -1);
          const int cols = 2, row_g = S(10);
          const int rows_need = (codes + cols - 1) / cols;
          int rh = (B - gy - S(76) - (rows_need - 1) * row_g) / rows_need;
          if (rh > S(80)) rh = S(80);
          if (rh < S(58)) rh = S(58);
          const int rows_fit = (B - gy - S(28) + row_g) / (rh + row_g);
          const int per = cols * rows_fit;
          int start = 0;
          const int foc_code = (int)focus - na;
          if (foc_code >= per) start = (foc_code / per) * per;
          const int cw = (w - S(28) - g) / cols;
          for (int v = 0; v < per; ++v) {
            const int i = na + start + v;
            if (i >= m.tile_count) break;
            const Tile& t = m.tiles[i];
            const int cx = x + S(14) + (v % cols) * (cw + g);
            const int cy = gy + S(14) + (v / cols) * (rh + row_g);
            const bool focused = (int)focus == i;
            card(cx, cy, cw, rh, focused, kNeutral, i);
            box(cx + S(20), cy + (rh - S(16)) / 2, S(16), S(16),
                tone_color(t.tone), S(8));
            const int pw = pill_width(t.pill);
            const int dw = t.detail ? tw(t.detail, f.line) + S(16) : 0;
            text(t.title, f.item, kInk, cx + S(52),
                 cy + (rh - lv_font_get_line_height(f.item)) / 2,
                 cw - S(52) - pw - dw - S(24));
            if (t.detail)
              text(t.detail, f.line, 0x6b7480, cx + cw - pw - dw - S(14),
                   cy + (rh - lv_font_get_line_height(f.line)) / 2, dw);
            if (pw)
              pill(cx + cw - pw - S(14), cy + (rh - S(42)) / 2, t.pill,
                   t.tone, false);
          }
          if (codes > per) {
            char more[64];
            snprintf(more, sizeof(more), "%d codes - keep scrolling", codes);
            text(more, f.line, kSlate, x + S(18), B - S(40), w - S(36));
          } else if (m.note[0]) {
            text(m.note, f.line, kSlate, x + S(18), B - S(40), w - S(36));
          }
        }
        break;
      }
      case kLayoutWorking: {
        const int hw = W * 42 / 100;
        card(L, T, hw, H, false, kNeutral, -1);
        box(L + S(16), T, hw - S(32), 2, kMBlue, 1);
        const int pad = S(28);
        pill(L + pad, T + pad, m.pill, kInfo, true);
        char pct[16];
        snprintf(pct, sizeof(pct), "%d", m.progress < 0 ? 0 : m.progress);
        text(pct, f.code, kInk, L + pad - S(4), T + pad + S(56),
             hw - 2 * pad);
        text("%", f.item, kSlate, L + pad + tw(pct, f.code) + S(6),
             T + pad + S(56) + lv_font_get_line_height(f.code) -
                 lv_font_get_line_height(f.item) - S(14),
             S(40));
        const int bar_y = T + pad + S(56) +
                          lv_font_get_line_height(f.code) + S(18);
        const int bar_w = hw - 2 * pad, bar_h = S(18);
        box(L + pad, bar_y, bar_w, bar_h, 0x1c232e, bar_h / 2);
        const int fill = bar_w * (m.progress < 0 ? 0 : m.progress) / 100;
        if (fill > bar_h)
          box(L + pad, bar_y, fill, bar_h, tone_color(kInfo), bar_h / 2);
        para(m.headline, f.item, kInk, L + pad, bar_y + S(34),
             hw - 2 * pad, 2);
        if (m.sub[0])
          text(m.sub, f.line, kSlate, L + pad,
               B - pad - lv_font_get_line_height(f.line), hw - 2 * pad);
        const int x = L + hw + g, w = R - x;
        const int cancel_h = S(104);
        const int counts_h = H - cancel_h - g;
        card(x, T, w, counts_h, false, kNeutral, -1);
        text(m.note, f.item, kInk, x + S(26), T + S(22),
             w - S(52));
        const int sy = T + S(22) + lv_font_get_line_height(f.item) + S(26);
        const int col_w = (w - S(52)) / (m.stat_count ? m.stat_count : 1);
        for (int i = 0; i < m.stat_count; ++i) {
          const int sx = x + S(26) + i * col_w;
          text(m.stats[i].value, f.title, tone_color(m.stats[i].tone), sx,
               sy, col_w - S(8));
          text(m.stats[i].label, f.line, kSlate, sx,
               sy + lv_font_get_line_height(f.title) + S(4), col_w - S(8));
        }
        {
          int total = 0;
          for (int i = 0; i < m.stat_count; ++i)
            total += atoi(m.stats[i].value);
          const int by = sy + lv_font_get_line_height(f.title) +
                         lv_font_get_line_height(f.line) + S(22);
          for (int i = 0; i < m.stat_count; ++i) {
            const int sx = x + S(26) + i * col_w;
            const int bw = col_w - S(24);
            box(sx, by, bw, S(6), 0x1c232e, S(3));
            const int fw = total > 0 ? bw * atoi(m.stats[i].value) / total
                                     : 0;
            if (fw > S(6))
              box(sx, by, fw, S(6), tone_color(m.stats[i].tone), S(3));
          }
        }
        if (m.footer[0])
          para(m.footer, f.line, kSlate, x + S(26),
               T + counts_h - S(24) -
                   2 * lv_font_get_line_height(f.line),
               w - S(52), 2);
        if (m.tile_count > 0)
          action_tile(m.tiles[0], 0, x, T + counts_h + g, w, cancel_h);
        break;
      }
      case kLayoutSummary: {
        const int act_h = S(92);
        const int top_h = H - act_h - g;
        hero(m, L, T, hero_w, top_h);
        const int x = L + hero_w + g, w = R - x;
        const int note_h = m.note[0] ? S(44) : 0;
        const int grid_h = top_h - note_h - (note_h ? S(10) : 0);
        const int tw_ = (w - g) / 2, th = (grid_h - g) / 2;
        for (int i = 0; i < m.card_count && i < 4; ++i)
          stat_card(m.cards[i], x + (i % 2) * (tw_ + g),
                    T + (i / 2) * (th + g), tw_, th);
        if (m.note[0])
          text(m.note, f.line, kSlate, x + S(4), T + grid_h + S(12), w);
        const int n = m.tile_count;
        if (n > 0) {
          const int tw2 = (W - (n - 1) * g) / n;
          for (int i = 0; i < n; ++i)
            action_tile(m.tiles[i], i, L + i * (tw2 + g), T + top_h + g,
                        tw2, act_h);
        }
        break;
      }
      case kLayoutManual: {
        const int band = S(48);
        pill(L + S(4), T + S(3), m.pill, m.pill_tone,
             m.pill_tone != kNeutral);
        if (m.toast[0]) {
          // Reserved band slot: toast never covers Back/STOP/Exit.
          const int bx = L + pill_width(m.pill) + S(24);
          toast_banner(m, bx, T, R - bx, band, true);
        } else {
          text(m.headline, f.line, kSlate,
               L + pill_width(m.pill) + S(24),
               T + (band - lv_font_get_line_height(f.line)) / 2,
               W - pill_width(m.pill) - S(40));
        }
        int y = T + band + S(10);
        const int corner_h = S(74);
        const int cw = (W - g) / 2;
        for (int i = 0; i < 4 && i < m.tile_count; ++i)
          action_tile(m.tiles[i], i, L + (i % 2) * (cw + g),
                      y + (i / 2) * (corner_h + S(10)), cw, corner_h);
        y += 2 * corner_h + 2 * S(10);
        const int high_h = S(76);
        if (m.tile_count > 4)
          action_tile(m.tiles[4], 4, L, y, W, high_h);
        y += high_h + S(10);
        const int bottom_h = B - y;
        if (m.tile_count > 5)
          action_tile(m.tiles[5], 5, L, y, W * 2 / 3 - g / 2, bottom_h);
        if (m.tile_count > 6)
          action_tile(m.tiles[6], 6, L + W * 2 / 3 + g / 2, y,
                      W - W * 2 / 3 - g / 2, bottom_h);
        break;
      }
    }
    return ok ? 0 : -1;
  }
};

}  // namespace cards
}  // namespace mdeck
#endif
