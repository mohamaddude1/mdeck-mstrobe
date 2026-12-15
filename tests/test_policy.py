#!/usr/bin/env python3
"""Policy/package exactness: delegates to tools/check_policy.py
(40/43/44 read+control+drive, no car-data/cds, complete
package.args + icon, no witness gate, no dev-HMAC artefacts)."""
import pathlib, runpy
runpy.run_path(str(pathlib.Path(__file__).resolve().parent.parent
                   / "tools" / "check_policy.py"), run_name="__main__")
print("mstrobe policy: ok")
