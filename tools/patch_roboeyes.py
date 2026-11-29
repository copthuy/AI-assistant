"""Apply the RoboEyes spaceBetween ordering fix to the upstream library.

Upstream declares `eyeLxDefault` before `spaceBetweenDefault`, so the default
member initializer reads an uninitialised member (C++ initialises in
declaration order). That produces garbage eye coordinates on ESP32. The local
copy used to carry the reorder; keep using the GitHub library and patch it at
build time instead.

Idempotent: a sentinel comment marks an already-patched header.
"""

from pathlib import Path

Import("env")

SENTINEL = "ROBOEYES_SPACE_ORDER"

SPACE_BLOCK = """
// Space between eyes
int spaceBetweenDefault = 10;
int spaceBetweenCurrent = spaceBetweenDefault;
int spaceBetweenNext = 10;
"""

SPACE_BLOCK_NEW = """
// Space between eyes (must be declared before the eye coordinates that use
// it). ROBOEYES_SPACE_ORDER
int spaceBetweenDefault = 10;
int spaceBetweenCurrent = spaceBetweenDefault;
int spaceBetweenNext = 10;
"""

ANCHOR = """
// EYE LEFT - Coordinates
"""


def find_header():
    libdeps = Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env.subst("$PIOENV")
    for candidate in libdeps.glob("*/src/FluxGarage_RoboEyes.h"):
        try:
            text = candidate.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        if "class RoboEyes" in text:
            return candidate
    return None


def apply_patch():
    header = find_header()
    if header is None:
        raise RuntimeError(
            "RoboEyes sources not found; check the lib_deps entry"
        )

    text = header.read_text(encoding="utf-8")
    if SENTINEL in text:
        return

    if SPACE_BLOCK not in text:
        raise RuntimeError(
            "RoboEyes header changed; update tools/patch_roboeyes.py"
        )
    text = text.replace(SPACE_BLOCK, "\n", 1)
    if ANCHOR not in text:
        raise RuntimeError(
            "RoboEyes eye-coordinate anchor changed; update "
            "tools/patch_roboeyes.py"
        )
    text = text.replace(ANCHOR, SPACE_BLOCK_NEW + ANCHOR, 1)
    header.write_text(text, encoding="utf-8")
    print("Patched RoboEyes spaceBetween ordering: %s" % header)


# The library may not be installed yet when pre scripts run, so also attach to
# the build action (same pattern as tools/patch_audio_i2s.py).
try:
    if find_header() is not None:
        apply_patch()
except Exception as exc:  # noqa: BLE001 - surfaced again by the build action
    print("RoboEyes early patch skipped: %s" % exc)

env.AddPreAction("buildprog", lambda *args, **kwargs: apply_patch())
