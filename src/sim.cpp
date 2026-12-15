// SPDX-License-Identifier: MPL-2.0
/* Desktop simulator screenshot renderer: drives the real C engine
 * with the mock transport + parked witness, builds the real LVGL-kit
 * Pages and renders them at the F90 panel size 1440x540 to PPM
 * (Makefile converts to PNG). Mock data only - no car outputs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mock.hpp"
#include "pages.hpp"
#include "nbt/ui/renderer.hpp"

using namespace mdeck::mstrobe;

namespace {
static View g_view;
nbt::ui::Frame g_frame;
nbt::ui::PageRenderer g_renderer;

bool write_ppm(const char* path, const nbt::ui::Frame& f) {
  FILE* out = fopen(path, "wb");
  if (!out) return false;
  fprintf(out, "P6\n%u %u\n255\n", static_cast<unsigned>(f.width),
          static_cast<unsigned>(f.height));
  for (size_t y = 0; y < f.height; ++y) {
    const unsigned char* row = f.pixels + y * f.stride;
    for (size_t x = 0; x < f.width; ++x) {
      const unsigned char rgb[3] = {row[x * 4 + 2], row[x * 4 + 1],
                                    row[x * 4]};
      fwrite(rgb, 1, 3, out);
    }
  }
  return fclose(out) == 0;
}

int render(const char* dir, const char* name, AppState& s, size_t focus) {
  nbt::ui::Page page;
  g_view.build(s, page, focus);
  page.focus = focus;
  memset(g_frame.pixels, 0, g_frame.stride * g_frame.height);
  g_renderer.invalidate();
  g_renderer.animate(page, 0);
  if (!g_renderer.render(page, g_frame)) {
    fprintf(stderr, "render failed: %s\n", name);
    return 1;
  }
  char path[512];
  snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
  if (!write_ppm(path, g_frame)) {
    fprintf(stderr, "cannot write %s\n", path);
    return 1;
  }
  printf("%s digest %08x\n", path, g_frame.digest());
  return 0;
}

AppState ready_state(Mock* mock, uint32_t now) {
  AppState s;
  s.init();
  s.diag_available = true;
  ms_init(&s.engine, &mock_transport, mock, 1);
  ms_set_settings(&s.engine, s.settings, now);
  mock_parked_witness(&s.engine, now);
  s.gate = ms_gate_check(&s.engine, now);
  return s;
}
}  // namespace

int main(int argc, char** argv) {
  const char* dir = argc > 1 ? argv[1] : "screenshots";
  g_frame.width = 1440; g_frame.height = 540;
  g_frame.stride = g_frame.width * 4;
  g_frame.pixels = static_cast<unsigned char*>(
      calloc(g_frame.stride, g_frame.height));
  if (!g_frame.pixels) return 1;
  int rc = 0;
  const uint32_t now = 10000;

  Mock mock;
  AppState s = ready_state(&mock, now);
  rc |= render(dir, "01-home-ready", s, 0);

  AppState run = ready_state(&mock, now);
  const ms_gate g = ms_start(&run.engine, MS_PAT_WIGWAG, now);
  printf("wigwag start gate=%d mock calls=%d\n", (int)g, mock.calls);
  run.gate = ms_gate_check(&run.engine, now);
  rc |= render(dir, "02-wigwag-running", run, 4);
  snprintf(run.toast, sizeof(run.toast), "Wigwag running");
  rc |= render(dir, "09-running-toast", run, 4);
  ms_stop(&run.engine, now + 250);

  AppState man = ready_state(&mock, now);
  ms_manual_toggle(&man.engine, MS_GRP_FL, 1, now);
  ms_manual_toggle(&man.engine, MS_GRP_HIGH, 1, now);
  man.screen = kManual;
  man.gate = ms_gate_check(&man.engine, now);
  rc |= render(dir, "03-manual", man, 0);
  ms_stop(&man.engine, now + 250);

  AppState opt = ready_state(&mock, now);
  opt.screen = kOptions;
  opt.options_return = kHome;
  rc |= render(dir, "04-options", opt, 1);

  AppState edited = ready_state(&mock, now);
  edited.settings.default_mode = MS_PAT_POLICE;
  edited.settings.flash_ms = 500;
  edited.settings.headlight_pct = 60;
  edited.settings.manual_steady = 0;
  edited.screen = kOptions;
  edited.options_return = kManual;
  snprintf(edited.toast, sizeof(edited.toast), "Settings saved");
  rc |= render(dir, "05-options-edited", edited, 2);

  AppState home2 = ready_state(&mock, now);
  home2.settings = edited.settings;
  rc |= render(dir, "06-home-edited", home2, 1);

  AppState stopped = ready_state(&mock, now);
  snprintf(stopped.toast, sizeof(stopped.toast),
           "Stopped - outputs handed back");
  rc |= render(dir, "08-home-toast", stopped, 4);

  AppState blocked = ready_state(&mock, now);
  snprintf(blocked.gate_reason, sizeof(blocked.gate_reason),
           "gear-not-park gear=1 speed=0 probe=timeout");
  snprintf(blocked.toast, sizeof(blocked.toast),
           "Can't start: gear-not-park gear=1 speed=0 probe=timeout");
  rc |= render(dir, "10-home-blocked", blocked, 0);
  AppState blocked_man = blocked;
  blocked_man.screen = kManual;
  rc |= render(dir, "11-manual-blocked", blocked_man, 0);

  AppState dead;
  dead.init();
  dead.diag_available = false;
  snprintf(dead.toast, sizeof(dead.toast), "Diagnostics not available");
  rc |= render(dir, "07-no-diag", dead, 0);

  free(g_frame.pixels);
  return rc;
}
