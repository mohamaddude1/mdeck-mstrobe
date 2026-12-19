// Editable settings + navigation rules (src/settings.hpp):
// defaults, clamp, push-cycle vs tilt-clamp edits, serialize/parse
// round-trip, corrupt input, atomic file save/load, and the
// BACK/OPTION screen rules behind the fixed exit.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../src/settings.hpp"

using namespace mdeck::mstrobe;

static bool same(const ms_settings& a, const ms_settings& b) {
  return a.default_mode == b.default_mode && a.flash_ms == b.flash_ms &&
         a.headlight_pct == b.headlight_pct &&
         a.manual_steady == b.manual_steady;
}

int main() {
  // Defaults = original behaviour.
  ms_settings d = ms_settings_default();
  assert(d.default_mode == MS_PAT_WIGWAG && d.flash_ms == 250 &&
         d.headlight_pct == 100 && d.manual_steady == 1);

  // Clamp: out-of-range everything.
  ms_settings wild = {99, 5000, 0, 7};
  ms_settings c = ms_settings_clamped(wild);
  assert(c.default_mode == MS_PAT_WIGWAG && c.flash_ms == 1000 &&
         c.headlight_pct == 10 && c.manual_steady == 1);
  ms_settings low = {0, 10, 250, 0};
  c = ms_settings_clamped(low);
  assert(c.default_mode == MS_PAT_WIGWAG && c.flash_ms == 250 &&
         c.headlight_pct == 100 && c.manual_steady == 0);

  // Push cycles with wrap; tilt clamps at the ends.
  ms_settings s = d;
  s = settings_adjust(s, kSetDefaultMode, 1, true);
  assert(s.default_mode == MS_PAT_POLICE);
  s.default_mode = MS_PAT_MANUAL;
  s = settings_adjust(s, kSetDefaultMode, 1, true);
  assert(s.default_mode == MS_PAT_WIGWAG);  // wrap
  s = settings_adjust(s, kSetDefaultMode, -1, false);
  assert(s.default_mode == MS_PAT_WIGWAG);  // tilt clamp, no wrap
  s.flash_ms = 1000;
  assert(settings_adjust(s, kSetFlashRate, 1, true).flash_ms == 250);
  assert(settings_adjust(s, kSetFlashRate, 1, false).flash_ms == 1000);
  assert(settings_adjust(s, kSetFlashRate, -1, false).flash_ms == 950);
  s.flash_ms = 250;
  assert(settings_adjust(s, kSetFlashRate, -1, false).flash_ms == 250);
  s.headlight_pct = 100;
  assert(settings_adjust(s, kSetHeadlights, 1, true).headlight_pct == 10);
  assert(settings_adjust(s, kSetHeadlights, -1, false).headlight_pct == 90);
  s.headlight_pct = 10;
  assert(settings_adjust(s, kSetHeadlights, -1, false).headlight_pct == 10);
  assert(settings_adjust(s, kSetManualSteady, 1, true).manual_steady == 0);
  assert(settings_adjust(d, kSetManualSteady, -1, false).manual_steady == 0);
  // Tilt direction is absolute, and default-mode tilt clamps.
  assert(settings_adjust(d, kSetManualSteady, 1, false).manual_steady == 1);
  { ms_settings m = d; m.default_mode = MS_PAT_MANUAL;
    assert(settings_adjust(m, kSetDefaultMode, 1, false).default_mode ==
           MS_PAT_MANUAL); }

  // Serialize/parse round-trip + tolerant parse.
  ms_settings want = {MS_PAT_POLICE, 500, 60, 0};
  char buf[256];
  const int n = settings_serialize(want, buf, sizeof(buf));
  assert(n > 0 && n < (int)sizeof(buf));
  assert(same(settings_parse(buf), want));
  assert(same(settings_parse(NULL), d));
  assert(same(settings_parse("garbage\n=nope\nflash_ms=abc\n"), 
              ms_settings_clamped(
                  ms_settings{MS_PAT_WIGWAG, 0, 100, 1})));
  ms_settings partial = settings_parse(
      "MSTROBE1\nunknown=1\ndefault_mode=manual\nheadlights_pct=30\n");
  assert(partial.default_mode == MS_PAT_MANUAL &&
         partial.headlight_pct == 30 && partial.flash_ms == 250 &&
         partial.manual_steady == 1);

  // Live-settings mirror pairs (Manager --setting keys/choices):
  // valid values apply, unknown/out-of-choice values are ignored.
  {
    ms_settings live = d;
    assert(settings_apply_live_pair(&live, "default_mode", "manual"));
    assert(settings_apply_live_pair(&live, "flash_ms", "550"));
    assert(settings_apply_live_pair(&live, "headlights_pct", "70"));
    assert(settings_apply_live_pair(&live, "manual_steady", "off"));
    assert(live.default_mode == MS_PAT_MANUAL && live.flash_ms == 550 &&
           live.headlight_pct == 70 && live.manual_steady == 0);
    assert(!settings_apply_live_pair(&live, "flash_ms", "275"));
    assert(!settings_apply_live_pair(&live, "flash_ms", "abc"));
    assert(!settings_apply_live_pair(&live, "headlights_pct", "15"));
    assert(!settings_apply_live_pair(&live, "default_mode", "strobe"));
    assert(!settings_apply_live_pair(&live, "unknown", "on"));
    assert(live.flash_ms == 550 && live.headlight_pct == 70);
    assert(settings_apply_live_pair(&live, "manual_steady", "on"));
    assert(live.manual_steady == 1);
  }

  // File persistence: save/load round-trip, missing dir, no tmp left.
  char dir[] = "/tmp/mstrobe-settings-test-XXXXXX";
  assert(mkdtemp(dir) != NULL);
  ms_settings out;
  assert(!settings_load(dir, &out) && same(out, d));  // absent = defaults
  assert(settings_save(dir, want));
  assert(settings_load(dir, &out) && same(out, want));
  char tmp[512];
  snprintf(tmp, sizeof(tmp), "%s/mstrobe-settings.txt.tmp", dir);
  struct stat st;
  assert(stat(tmp, &st) != 0);  // renamed away
  ms_settings want2 = {MS_PAT_COVERT, 750, 40, 1};
  assert(settings_save(dir, want2));  // overwrite
  assert(settings_load(dir, &out) && same(out, want2));
  assert(!settings_save("", want));
  assert(!settings_load("", &out) && same(out, d));
  char path[512];
  snprintf(path, sizeof(path), "%s/mstrobe-settings.txt", dir);
  remove(path);
  rmdir(dir);

  // Navigation: BACK exits only from home; Options returns to its
  // opener; OPTION toggles.
  assert(nav_back(kHome, kHome) == -1);
  assert(nav_back(kManual, kHome) == kHome);
  assert(nav_back(kOptions, kHome) == kHome);
  assert(nav_back(kOptions, kManual) == kManual);
  assert(nav_option(kHome, kHome) == kOptions);
  assert(nav_option(kManual, kHome) == kOptions);
  assert(nav_option(kOptions, kManual) == kManual);

  printf("mstrobe settings/nav: ok\n");
  return 0;
}
