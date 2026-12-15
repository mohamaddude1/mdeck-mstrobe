// Wheel-scroll regression: the SDK renderer only invalidates the Custom
// canvas when custom.key changes (ui/redraw.cpp redraw_region), and the
// page digest alone does not redraw it. So custom.key MUST vary with
// focus on every screen, or turning the iDrive wheel moves focus
// invisibly ("can't scroll"). Also pin items==tiles so every focus slot
// the wheel can land on is actually drawn.
#include <stdio.h>
#include <stdlib.h>
#include "pages.hpp"
#include "nbt/ui/nav.hpp"
#include "nbt/ui/renderer.hpp"
using namespace mdeck::mstrobe;
static int fails = 0, total = 0;
#define CK(x) do { total++; if (!(x)) { fails++; \
  printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
int main() {
  const int screens[3] = {kHome, kManual, kOptions};
  for (int si = 0; si < 3; ++si) {
    AppState s; s.init(); s.screen = screens[si];
    s.diag_available = true;
    static View v;
    nbt::ui::Page p;
    v.build(s, p, 0);
    const size_t n = v.items.count();
    CK(n >= 5);
    CK((size_t)v.model.tile_count == n);  // every focus slot drawn
    uint32_t keys[24];
    for (size_t f = 0; f < n; ++f) {
      v.build(s, p, f);
      keys[f] = v.custom.key;
      CK(keys[f] != 0);
      CK(p.custom == &v.custom);
      for (size_t g = 0; g < f; ++g) CK(keys[f] != keys[g]);
    }
    // Same focus + same state: stable key (no needless full redraws).
    v.build(s, p, 1);
    CK(v.custom.key == keys[1]);
  }
  // SDK Nav: wheel detents become Next/Prev and move focus (wrapping).
  {
    AppState s; s.init(); s.diag_available = true;
    static View v; nbt::ui::Page p; v.build(s, p, 0); p.focus = 0;
    nbt::ui::Nav nav;
    nbt_controller_wire_state st; memset(&st, 0, sizeof(st));
    st.connected = 1;
    nbt::controller::Event ev; ev.pressed = 0; ev.released = 0;
    ev.rotation = 3; nav.controller(st, ev, 1000);
    int nexts = 0;
    for (nbt::ui::NavEvent e; nav.next(1000, &e);) {
      CK(e.key == nbt::ui::kNavNext); nexts++;
      CK(nbt::ui::move_focus(p, e.key, v.items.count()));
    }
    CK(nexts == 3 && p.focus == 3);
    ev.rotation = -4; nav.controller(st, ev, 2000);
    int prevs = 0;
    for (nbt::ui::NavEvent e; nav.next(2000, &e);) {
      CK(e.key == nbt::ui::kNavPrev); prevs++;
      CK(nbt::ui::move_focus(p, e.key, v.items.count()));
    }
    CK(prevs == 4 && p.focus == v.items.count() - 1);  // wrapped
  }
  // Touch regression, exactly like the car loop: build + show, then
  // build + show AGAIN with no invalidate (unchanged page: the
  // renderer does not redraw, so the Custom draw callback does not
  // run again), then tap. View::build used to clear the recorded
  // touch rectangles every frame, so every tap on a static screen
  // hit an empty list ("not touchscreen"; renders masked it by
  // invalidating). Every tile on home/manual/options (patterns,
  // STOP, Options, settings, Back, Exit) must choose its slot.
  {
    static View v;
    nbt::ui::Frame frame;
    frame.width = 1440; frame.height = 540;
    frame.stride = frame.width * 4;
    frame.pixels = static_cast<unsigned char*>(
        calloc(frame.stride, frame.height));
    CK(frame.pixels != NULL);
    nbt::ui::PageRenderer renderer;
    const int screens[3] = {kHome, kManual, kOptions};
    const char* names[3] = {"home", "manual", "options"};
    for (int si = 0; si < 3; ++si) {
      AppState s; s.init(); s.screen = screens[si];
      s.diag_available = true;
      nbt::ui::Page p;
      v.build(s, p, 0); p.focus = 0;
      renderer.invalidate();
      CK(renderer.render(p, frame));
      mdeck::cards::Rect rects[mdeck::cards::kMaxTiles];
      const int n = v.hits.count;
      for (int i = 0; i < n; ++i) rects[i] = v.hits.rects[i];
      CK(n == (int)v.items.count());
      for (int i = 0; i < n; ++i) {
        v.build(s, p, 0); p.focus = 0;  // next frame, unchanged
        CK(renderer.render(p, frame));
        nbt::ui::Nav nav;
        nav.configure_touch(renderer.row_height(), 540 / 20, 1440 / 4,
                            1000);
        nbt::touch::Event e;
        e.phase = nbt::touch::Down;
        e.x = rects[i].x + rects[i].w / 2;
        e.y = rects[i].y + rects[i].h / 2;
        nav.touch(e, 1000);
        e.phase = nbt::touch::Up;
        nav.touch(e, 1100);
        nbt::ui::Action a; a.kind = nbt::ui::Action::kNone; a.index = 0;
        for (nbt::ui::NavEvent ev; nav.next(1100, &ev);)
          a = nbt::ui::handle(p, ev, renderer);
        if (a.kind != nbt::ui::Action::kChoose ||
            (int)a.index != rects[i].slot)
          printf("FAIL touch %s slot %d -> kind %d index %u\n",
                 names[si], rects[i].slot, (int)a.kind,
                 (unsigned)a.index);
        CK(a.kind == nbt::ui::Action::kChoose &&
           (int)a.index == rects[i].slot);
      }
    }
    // Long press = kHold for the slot (main maps it to choose);
    // drag up scrolls focus; swipe right is Back (exit from home).
    AppState s; s.init(); s.diag_available = true;
    nbt::ui::Page p;
    v.build(s, p, 0); p.focus = 0;
    renderer.invalidate();
    CK(renderer.render(p, frame));
    const mdeck::cards::Rect r0 = v.hits.rects[0];
    v.build(s, p, 0); p.focus = 0;
    CK(renderer.render(p, frame));
    {
      nbt::ui::Nav nav;
      nav.configure_touch(renderer.row_height(), 540 / 20, 1440 / 4, 1000);
      nbt::touch::Event e;
      e.phase = nbt::touch::Down;
      e.x = r0.x + r0.w / 2; e.y = r0.y + r0.h / 2;
      nav.touch(e, 1000);
      e.phase = nbt::touch::Up;
      nav.touch(e, 2200);
      nbt::ui::Action a; a.kind = nbt::ui::Action::kNone; a.index = 99;
      for (nbt::ui::NavEvent ev; nav.next(2200, &ev);)
        a = nbt::ui::handle(p, ev, renderer);
      CK(a.kind == nbt::ui::Action::kHold && a.index == 0);
    }
    {
      nbt::ui::Nav nav;
      nav.configure_touch(renderer.row_height(), 540 / 20, 1440 / 4, 1000);
      const int xs[] = {720, 720, 720};
      const int ys[] = {420, 300, 180};
      nbt::touch::Event e;
      e.phase = nbt::touch::Down; e.x = xs[0]; e.y = ys[0];
      nav.touch(e, 1000);
      for (int i = 1; i < 3; ++i) {
        e.phase = nbt::touch::Move; e.x = xs[i]; e.y = ys[i];
        nav.touch(e, 1000 + (uint64_t)i * 50);
      }
      e.phase = nbt::touch::Up; e.x = xs[2]; e.y = ys[2];
      nav.touch(e, 1200);
      p.focus = 0;
      for (nbt::ui::NavEvent ev; nav.next(1200, &ev);)
        nbt::ui::handle(p, ev, renderer);
      CK(p.focus > 0);
    }
    {
      nbt::ui::Nav nav;
      nav.configure_touch(renderer.row_height(), 540 / 20, 1440 / 4, 1000);
      nbt::touch::Event e;
      e.phase = nbt::touch::Down; e.x = 200; e.y = 270;
      nav.touch(e, 1000);
      e.phase = nbt::touch::Move; e.x = 640; e.y = 274;
      nav.touch(e, 1050);
      e.phase = nbt::touch::Up;
      nav.touch(e, 1100);
      nbt::ui::Action a; a.kind = nbt::ui::Action::kNone; a.index = 0;
      for (nbt::ui::NavEvent ev; nav.next(1100, &ev);)
        a = nbt::ui::handle(p, ev, renderer);
      CK(a.kind == nbt::ui::Action::kBack);
    }
    // Stale screen: build Options, tap before it is drawn - the
    // home rectangles must not fire Options actions.
    {
      AppState opt; opt.init(); opt.diag_available = true;
      opt.screen = kOptions;
      v.build(opt, p, 0); p.focus = 0;
      nbt::ui::Nav nav;
      nav.configure_touch(renderer.row_height(), 540 / 20, 1440 / 4, 1000);
      nbt::touch::Event e;
      e.phase = nbt::touch::Down;
      e.x = r0.x + r0.w / 2; e.y = r0.y + r0.h / 2;
      nav.touch(e, 1000);
      e.phase = nbt::touch::Up;
      nav.touch(e, 1100);
      nbt::ui::Action a; a.kind = nbt::ui::Action::kNone; a.index = 0;
      for (nbt::ui::NavEvent ev; nav.next(1100, &ev);)
        a = nbt::ui::handle(p, ev, renderer);
      CK(a.kind != nbt::ui::Action::kChoose);
    }
    free(frame.pixels);
  }
  // Touch + controller actions through the real renderer/handle:
  // tap and hold choose the tile under the finger, drag scrolls
  // focus, swipe-right is BACK, tilt L/R is kOther (Options adjust),
  // OPTION/BACK/long-BACK map to kOption/kBack/kQuit. Header tap
  // region (exit, y<80 in main) must not overlap any tile: home
  // tiles start below y=80, and (1300,97) is the Police tile.
  {
    AppState s; s.init(); s.diag_available = true;
    static View v; nbt::ui::Page p; v.build(s, p, 0); p.focus = 0;
    nbt::ui::Frame frame; frame.width = 1440; frame.height = 540;
    frame.stride = frame.width * 4;
    frame.pixels = (unsigned char*)calloc(frame.stride, frame.height);
    nbt::ui::PageRenderer renderer; renderer.invalidate();
    CK(renderer.render(p, frame));
    CK(renderer.hit(1300, 40).kind == nbt::ui::Hit::kNone);
    nbt::ui::Hit police = renderer.hit(1300, 97);
    CK(police.kind == nbt::ui::Hit::kSlot && police.index == 1);
    // Every tile centre hits its own slot on every screen.
    const int screens2[3] = {kHome, kManual, kOptions};
    for (int si = 0; si < 3; ++si) {
      s.screen = screens2[si]; v.build(s, p, 0); p.focus = 0;
      renderer.invalidate(); CK(renderer.render(p, frame));
      CK(v.hits.count == (int)v.items.count());
      for (int i = 0; i < v.hits.count; ++i) {
        const mdeck::cards::Rect& r = v.hits.rects[i];
        nbt::ui::Hit h = renderer.hit(r.x + r.w / 2, r.y + r.h / 2);
        CK(h.kind == nbt::ui::Hit::kSlot && (int)h.index == r.slot);
        CK(r.y >= 80);  // no tile under the header exit region
      }
    }
    // Tap and hold on the Options Exit tile both choose it (main
    // treats kHold as kChoose); tap on a setting chooses it.
    s.screen = kOptions; v.build(s, p, 0); p.focus = 0;
    renderer.invalidate(); CK(renderer.render(p, frame));
    const mdeck::cards::Rect& exit_r = v.hits.rects[v.hits.count - 1];
    nbt::ui::NavEvent e; e.key = nbt::ui::kNavTap;
    e.x = exit_r.x + exit_r.w / 2; e.y = exit_r.y + exit_r.h / 2;
    nbt::ui::Action a = nbt::ui::handle(p, e, renderer);
    CK(a.kind == nbt::ui::Action::kChoose &&
       v.actions[a.index] == kActExit);
    e.key = nbt::ui::kNavHold;
    a = nbt::ui::handle(p, e, renderer);
    CK(a.kind == nbt::ui::Action::kHold &&
       v.actions[a.index] == kActExit);
    const mdeck::cards::Rect& set_r = v.hits.rects[1];  // Flash rate
    e.key = nbt::ui::kNavTap;
    e.x = set_r.x + set_r.w / 4; e.y = set_r.y + set_r.h / 2;
    a = nbt::ui::handle(p, e, renderer);
    CK(a.kind == nbt::ui::Action::kChoose &&
       v.actions[a.index] == kActSetting &&
       v.action_arg[a.index] == kSetFlashRate);
    // Tilt left/right in Options: kOther, focus unmoved (adjust).
    p.focus = 1;
    e.key = nbt::ui::kNavRight; e.x = e.y = 0;
    a = nbt::ui::handle(p, e, renderer);
    CK(a.kind == nbt::ui::Action::kOther && p.focus == 1);
    e.key = nbt::ui::kNavLeft;
    a = nbt::ui::handle(p, e, renderer);
    CK(a.kind == nbt::ui::Action::kOther && p.focus == 1);
    // BACK / OPTION / long-BACK quit.
    e.key = nbt::ui::kNavBack;
    CK(nbt::ui::handle(p, e, renderer).kind == nbt::ui::Action::kBack);
    e.key = nbt::ui::kNavOption;
    CK(nbt::ui::handle(p, e, renderer).kind == nbt::ui::Action::kOption);
    e.key = nbt::ui::kNavQuit;
    CK(nbt::ui::handle(p, e, renderer).kind == nbt::ui::Action::kQuit);
    free(frame.pixels);
  }
  // Touch gestures -> nav moves: drag up scrolls, swipe right is
  // BACK, tap/hold carry coordinates.
  {
    nbt::ui::Nav nav; nbt::ui::NavEvent e;
    nbt::touch::Event t; t.phase = nbt::touch::Down; t.x = 700; t.y = 400;
    nav.touch(t, 0);
    t.phase = nbt::touch::Move; t.y = 280; nav.touch(t, 50);
    CK(nav.next(50, &e) && e.key == nbt::ui::kNavNext);
    CK(nav.next(50, &e) && e.key == nbt::ui::kNavNext);
    t.phase = nbt::touch::Up; nav.touch(t, 60);
    CK(!nav.next(60, &e));  // drag does not also tap
    t.phase = nbt::touch::Down; t.x = 200; t.y = 300; nav.touch(t, 100);
    t.phase = nbt::touch::Move; t.x = 600; nav.touch(t, 150);
    CK(nav.next(150, &e) && e.key == nbt::ui::kNavBack);
    t.phase = nbt::touch::Up; nav.touch(t, 160);
    t.phase = nbt::touch::Down; t.x = 1300; t.y = 40; nav.touch(t, 200);
    t.phase = nbt::touch::Up; nav.touch(t, 300);
    CK(nav.next(300, &e) && e.key == nbt::ui::kNavTap &&
       e.x == 1300 && e.y == 40);
    t.phase = nbt::touch::Down; nav.touch(t, 400);
    t.phase = nbt::touch::Up; nav.touch(t, 1600);
    CK(nav.next(1600, &e) && e.key == nbt::ui::kNavHold);
  }
  // v0.3.8: visible Exit on home, reserved-space toast (SDK page
  // toast must stay NULL and tile geometry must not move when a
  // toast appears, so STOP/Back are never covered or shifted),
  // ACTIVE running warning (no moving-car gate).
  {
    static View v;
    nbt::ui::Frame frame; frame.width = 1440; frame.height = 540;
    frame.stride = frame.width * 4;
    frame.pixels = (unsigned char*)calloc(frame.stride, frame.height);
    nbt::ui::PageRenderer renderer;
    const int screens3[3] = {kHome, kManual, kOptions};
    for (int si = 0; si < 3; ++si) {
      AppState s; s.init(); s.screen = screens3[si];
      s.diag_available = true;
      nbt::ui::Page p;
      v.build(s, p, 0); p.focus = 0;
      CK(p.toast == NULL);
      renderer.invalidate(); CK(renderer.render(p, frame));
      mdeck::cards::Rect before[mdeck::cards::kMaxTiles];
      const int n = v.hits.count;
      for (int i = 0; i < n; ++i) before[i] = v.hits.rects[i];
      snprintf(s.toast, sizeof(s.toast), "%s",
               si == 2 ? "Settings saved"
                       : "Diagnostics not available");
      v.build(s, p, 0); p.focus = 0;
      CK(p.toast == NULL);  // no SDK overlay over STOP/Back
      CK(strcmp(v.model.toast, s.toast) == 0);
      renderer.invalidate(); CK(renderer.render(p, frame));
      CK(v.hits.count == n);
      for (int i = 0; i < n; ++i)
        CK(v.hits.rects[i].x == before[i].x &&
           v.hits.rects[i].y == before[i].y &&
           v.hits.rects[i].w == before[i].w &&
           v.hits.rects[i].h == before[i].h &&
           v.hits.rects[i].slot == before[i].slot);
    }
    // Home: STOP, Options, Exit are the last three, in that order.
    AppState s; s.init(); s.diag_available = true;
    nbt::ui::Page p; v.build(s, p, 0);
    CK(v.items.count() == 7);
    CK(v.actions[4] == kActStop && v.actions[5] == kActOptions &&
       v.actions[6] == kActExit);
    CK(strcmp(v.model.tiles[6].title, "Exit app") == 0);
    // Running: ACTIVE pill + STOP line, no park/auto-stop text.
    s.engine.running = MS_PAT_WIGWAG;
    v.build(s, p, 4);
    CK(strcmp(v.model.pill, "ACTIVE") == 0);
    CK(strstr(v.model.sub, "STOP hands everything back") != NULL);
    CK(strstr(v.model.sub, "Auto-stops") == NULL);
    CK(strstr(v.model.sub, "Park") == NULL);
    CK(strcmp(v.model.tiles[0].pill, "ACTIVE") == 0);
    s.screen = kManual; s.engine.running = MS_PAT_MANUAL;
    v.build(s, p, 0);
    CK(strcmp(v.model.pill, "ACTIVE") == 0);
    CK(strstr(v.model.headline, "STOP hands everything back") != NULL);
    CK(strstr(v.model.headline, "Auto-stops") == NULL);
    free(frame.pixels);
  }
  printf("test_wheel %d/%d\n", total - fails, total);
  return fails ? 1 : 0;
}
