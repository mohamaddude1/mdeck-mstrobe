#!/usr/bin/env python3
"""Fail if engine constants, release/package.args, or the release set
drift: policy exactly 40:read+control+drive,43:read+control+drive,
44:read+control+drive (3 rules / 65 chars; read class =
TesterPresent 3E 00 keepalive, <=12/160; drive lifts the Manager
standing-still gate - NO moving-car gate, v0.4.1), complete
package.args (--app/--compat/--bridge/--bridge-uses/--bridge-optional/
--bridge-diag/--icon/--name), NO car-data cap and NO --bridge-cds
speed/gear declaration, no witness source/test left, bridge 1.20,
touch optional, status + live-settings --setting mirrors of OPTIONS
(<=6 choices each), icon present, BDC outputs / FLM pacing / 100%
headlights pinned in the engine, and no dev-HMAC package artefacts
(policy.json/app.json/dist/*.nbtapp/tools/package.py) left."""
import os, re

APP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
hdr = open(os.path.join(APP, "src", "mstrobe.h")).read()
src = open(os.path.join(APP, "src", "mstrobe.c")).read()
assert "{0x0D, 0x0E, 0x10, 0x11, 0x20, 0x21}" in src
assert "#define MS_BDC 0x40" in hdr
assert "#define MS_FLM_L 0x43" in hdr and "#define MS_FLM_R 0x44" in hdr
assert "#define MS_FLM_PACING_MS 250" in hdr
assert "#define MS_HEADLIGHT_PWM 100" in hdr
assert "ms_witness" not in hdr and "ms_set_witness" not in hdr + src
assert "speed_kmh" not in hdr and "gear_park" not in hdr
assert not os.path.exists(os.path.join(APP, "src", "witness.hpp"))
assert not os.path.exists(os.path.join(APP, "tests", "test_witness.cpp"))

def parse_args(path):
    lines = [l.strip() for l in open(path) if l.strip()
             and not l.strip().startswith("#")]
    out = {}
    i = 0
    while i < len(lines):
        assert lines[i].startswith("--"), lines[i]
        out.setdefault(lines[i], []).append(lines[i + 1])
        i += 2
    return out

a = parse_args(os.path.join(APP, "release", "package.args"))
for flag in ("--app", "--compat", "--bridge", "--bridge-uses",
             "--bridge-optional", "--bridge-diag",
             "--icon", "--name", "--text"):
    assert flag in a, flag
assert a["--app"] == ["mdeck-mstrobe"]
assert a["--compat"] == ["nbt_6.5_armv7"]
# Bridge 1.20 unified. diag REQUIRED; NO car-data (no moving-car
# gate to feed). touch optional; status + live-settings optional.
assert a["--bridge"] == ["1.20"]
uses = a["--bridge-uses"][0].split(",")
assert uses == ["show", "controller", "diag"], uses
assert "car-data" not in uses
optional = a["--bridge-optional"][0].split(",")
assert optional == ["touch", "status", "live-settings"], optional
assert "runner" not in optional
# --setting mirrors OPTIONS keys; Manager GUI/packager: <=12
# settings, <=6 choices each, default must be a choice.
assert a["--setting"] == [
    "default_mode|Default mode|wigwag|wigwag,police,covert,manual",
    "flash_ms|Flash rate ms|250|250,400,550,700,850,1000",
    "headlights_pct|Headlights pct|100|10,30,50,70,90,100",
    "manual_steady|Manual steady|on|on,off"], a["--setting"]
for setting in a["--setting"]:
    key, label, default, choices = setting.split("|")
    assert 1 <= len(choices.split(",")) <= 6
    assert default in choices.split(",")
pol = a["--bridge-diag"][0]
assert pol == "40:read+control+drive,43:read+control+drive,44:read+control+drive", pol
assert len(pol) == 65, len(pol)
assert len(pol.split(",")) <= 12 and len(pol) <= 160
assert pol.count("+drive") == 3  # Manager must forward while moving
assert "--bridge-cds" not in a  # no speed/gear declaration
assert "driving." not in open(os.path.join(APP, "release", "package.args")).read()
assert a["--icon"] == ["release/icon.png"]
assert a["--name"] == ["MDeck MStrobe"]
icon = os.path.join(APP, "release", "icon.png")
assert 0 < os.path.getsize(icon) <= 128 * 1024
with open(icon, "rb") as f:
    data = f.read(33)
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    # IHDR: 256x256, 8-bit, colour type 6 (RGBA), non-interlaced.
    import struct
    w, h, depth, colour, _comp, _filt, interlace = struct.unpack(
        ">IIBBBBB", data[16:29])
    assert (w, h, depth, colour, interlace) == (256, 256, 8, 6, 0), \
        (w, h, depth, colour, interlace)

for gone in ("policy.json", "app.json", "dist", "ui",
             os.path.join("tools", "package.py"), ".dev-policy-key"):
    assert not os.path.exists(os.path.join(APP, gone)), gone
for dirpath, _dirs, files in os.walk(APP):
    if "build" in dirpath.split(os.sep):
        continue
    for fn in files:
        assert not fn.endswith(".nbtapp"), fn

mk = open(os.path.join(APP, "Makefile")).read()
assert "VERSION ?= 0.4.1" in mk
print("mstrobe policy/package.args exact: bridge 1.20, diag "
      "required, no car-data/cds, touch optional, "
      "40:read+control+drive,43:read+control+drive,"
      "44:read+control+drive (3 rules/65 chars), "
      "status+live-settings --setting x4, version 0.4.1, icon, "
      "no witness gate, no dev-HMAC artefacts")
