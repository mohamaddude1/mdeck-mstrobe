// SPDX-License-Identifier: MPL-2.0
/* Editable settings (Options menu) + screen navigation rules.
 * Pure logic, host-tested in tests/test_settings.cpp; the car shell
 * (src/main.cpp) loads/saves the file in Lifecycle::data_dir() and
 * applies values to the engine live. Format is plain key=value so
 * it can be inspected/repaired by hand:
 *   MSTROBE1
 *   default_mode=wigwag|police|covert|manual
 *   flash_ms=250..1000
 *   headlights_pct=10..100
 *   manual_steady=0|1
 * Unknown keys/lines are ignored, values are clamped, a missing or
 * unreadable file means defaults. */
#ifndef MDECK_MSTROBE_SETTINGS_HPP
#define MDECK_MSTROBE_SETTINGS_HPP
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "mstrobe.h"

namespace mdeck {
namespace mstrobe {

enum Screen { kHome = 0, kManual, kOptions };
enum SettingField {
  kSetDefaultMode = 0,
  kSetFlashRate,
  kSetHeadlights,
  kSetManualSteady,
  kSetFieldCount
};

/* BACK: home exits the app, manual returns home, options returns to
 * wherever it was opened from. -1 = exit (STOP + hand back first).
 * This is the exit that was broken on the car: BACK on the home
 * screen used to do nothing, and there was no Exit item at all. */
inline int nav_back(int screen, int options_return) {
  if (screen == kHome) return -1;
  if (screen == kOptions) return options_return;
  return kHome;
}
/* OPTION button toggles the Options menu from any screen. */
inline int nav_option(int screen, int options_return) {
  return screen == kOptions ? options_return : kOptions;
}

inline const char* mode_key(int pattern) {
  switch (pattern) {
    case MS_PAT_POLICE: return "police";
    case MS_PAT_COVERT: return "covert";
    case MS_PAT_MANUAL: return "manual";
    default: return "wigwag";
  }
}
inline int mode_from_key(const char* v) {
  if (!strcmp(v, "police")) return MS_PAT_POLICE;
  if (!strcmp(v, "covert")) return MS_PAT_COVERT;
  if (!strcmp(v, "manual")) return MS_PAT_MANUAL;
  return MS_PAT_WIGWAG;
}

/* One edit step. Push = +1 with wrap; tilt left/right = -1/+1
 * clamped at the ends. Flash steps 50 ms, headlights 10%. */
inline ms_settings settings_adjust(ms_settings s, int field, int delta,
                                   bool wrap) {
  switch (field) {
    case kSetDefaultMode: {
      int m = s.default_mode + delta;
      if (wrap) {
        if (m > MS_PAT_MANUAL) m = MS_PAT_WIGWAG;
        if (m < MS_PAT_WIGWAG) m = MS_PAT_MANUAL;
      } else {  // tilt clamps: Manual + right stays Manual
        if (m > MS_PAT_MANUAL) m = MS_PAT_MANUAL;
        if (m < MS_PAT_WIGWAG) m = MS_PAT_WIGWAG;
      }
      s.default_mode = m;
      break;
    }
    case kSetFlashRate: {
      int v = (int)s.flash_ms + delta * 50;
      if (wrap && v > MS_FLASH_MAX_MS) v = MS_FLASH_MIN_MS;
      if (wrap && v < MS_FLASH_MIN_MS) v = MS_FLASH_MAX_MS;
      s.flash_ms = (uint16_t)v;
      break;
    }
    case kSetHeadlights: {
      int v = (int)s.headlight_pct + delta * 10;
      if (wrap && v > 100) v = MS_HEADLIGHT_MIN_PCT;
      if (wrap && v < MS_HEADLIGHT_MIN_PCT) v = 100;
      s.headlight_pct = (uint8_t)v;
      break;
    }
    case kSetManualSteady:
      // Push/tap toggles; tilt sets by direction.
      s.manual_steady = wrap ? (s.manual_steady ? 0 : 1)
                             : (delta > 0 ? 1 : 0);
      break;
    default:
      break;
  }
  return ms_settings_clamped(s);
}

/* Manager live-settings mirror (release/package.args --setting lines,
 * capability live-settings): same keys/choices as the OPTIONS menu.
 * Apply one key=value from Lifecycle::settings(); unknown key or a
 * value outside the declared choices is ignored (false, *s intact
 * for that key). SDK settings are read-only to the app, so OPTIONS
 * edits cannot write back to the Manager: last writer wins, a
 * Manager/phone edit overlays the data_dir file on settings_changed. */
inline bool settings_apply_live_pair(ms_settings* s, const char* key,
                                     const char* value) {
  if (!s || !key || !value || !value[0]) return false;
  ms_settings next = *s;
  if (!strcmp(key, "default_mode")) {
    if (strcmp(value, "wigwag") && strcmp(value, "police") &&
        strcmp(value, "covert") && strcmp(value, "manual"))
      return false;
    next.default_mode = mode_from_key(value);
  } else if (!strcmp(key, "flash_ms") ||
             !strcmp(key, "headlights_pct")) {
    char* end = NULL;
    const long v = strtol(value, &end, 10);
    if (!end || *end) return false;
    if (key[0] == 'f') {
      if (v < MS_FLASH_MIN_MS || v > MS_FLASH_MAX_MS || v % 50) return false;
      next.flash_ms = (uint16_t)v;
    } else {
      if (v < MS_HEADLIGHT_MIN_PCT || v > 100 || v % 10) return false;
      next.headlight_pct = (uint8_t)v;
    }
  } else if (!strcmp(key, "manual_steady")) {
    if (!strcmp(value, "on") || !strcmp(value, "1")) next.manual_steady = 1;
    else if (!strcmp(value, "off") || !strcmp(value, "0"))
      next.manual_steady = 0;
    else return false;
  } else {
    return false;
  }
  *s = ms_settings_clamped(next);
  return true;
}

inline int settings_serialize(const ms_settings& s, char* buf, size_t cap) {
  const ms_settings c = ms_settings_clamped(s);
  return snprintf(buf, cap,
                  "MSTROBE1\n"
                  "default_mode=%s\n"
                  "flash_ms=%u\n"
                  "headlights_pct=%u\n"
                  "manual_steady=%d\n",
                  mode_key(c.default_mode), (unsigned)c.flash_ms,
                  (unsigned)c.headlight_pct, c.manual_steady);
}

inline ms_settings settings_parse(const char* text) {
  ms_settings s = ms_settings_default();
  if (!text) return s;
  const char* p = text;
  while (*p) {
    char line[96];
    size_t n = 0;
    while (p[n] && p[n] != '\n' && n + 1 < sizeof(line)) {
      line[n] = p[n];
      ++n;
    }
    line[n] = 0;
    while (*p && *p != '\n') ++p;
    if (*p == '\n') ++p;
    char* eq = strchr(line, '=');
    if (!eq) continue;
    *eq = 0;
    const char* v = eq + 1;
    if (!strcmp(line, "default_mode"))
      s.default_mode = mode_from_key(v);
    else if (!strcmp(line, "flash_ms"))
      s.flash_ms = (uint16_t)atoi(v);
    else if (!strcmp(line, "headlights_pct"))
      s.headlight_pct = (uint8_t)atoi(v);
    else if (!strcmp(line, "manual_steady"))
      s.manual_steady = atoi(v) ? 1 : 0;
  }
  return ms_settings_clamped(s);
}

inline bool settings_path(const char* dir, const char* name, char* buf,
                          size_t cap) {
  if (!dir || !dir[0]) return false;
  return snprintf(buf, cap, "%s/%s", dir, name) < (int)cap;
}

/* Load from <dir>/mstrobe-settings.txt; false = defaults in *out. */
inline bool settings_load(const char* dir, ms_settings* out) {
  *out = ms_settings_default();
  char path[512];
  if (!settings_path(dir, "mstrobe-settings.txt", path, sizeof(path)))
    return false;
  FILE* f = fopen(path, "rb");
  if (!f) return false;
  char buf[1024];
  const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
  fclose(f);
  buf[n] = 0;
  *out = settings_parse(buf);
  return true;
}

/* Save atomically (tmp + rename) so a power cut mid-write cannot
 * leave a torn file; the old settings survive until the rename. */
inline bool settings_save(const char* dir, const ms_settings& s) {
  char path[512], tmp[512];
  if (!settings_path(dir, "mstrobe-settings.txt", path, sizeof(path)) ||
      !settings_path(dir, "mstrobe-settings.txt.tmp", tmp, sizeof(tmp)))
    return false;
  char buf[256];
  const int n = settings_serialize(s, buf, sizeof(buf));
  if (n <= 0 || n >= (int)sizeof(buf)) return false;
  FILE* f = fopen(tmp, "wb");
  if (!f) return false;
  bool ok = fwrite(buf, 1, (size_t)n, f) == (size_t)n;
  if (ok && fflush(f) == 0) fsync(fileno(f));
  else ok = false;
  if (fclose(f) != 0) ok = false;
  if (!ok || rename(tmp, path) != 0) {
    remove(tmp);
    return false;
  }
  // Best effort: make the rename itself survive a power cut.
  const int dfd = open(dir, O_RDONLY);
  if (dfd >= 0) { fsync(dfd); close(dfd); }
  return true;
}

}  // namespace mstrobe
}  // namespace mdeck
#endif
