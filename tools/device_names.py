"""Advertised BLE names of the grinder, shared by tools/grinder.py and tools/ble/grinder-ble.py.

The firmware advertises "jaapp-gbw". Boards that still run firmware older than that advertise
"GrindByWeight" and must stay findable so they can be updated over BLE. This is the only place in
tools/ that holds the legacy name as a literal (test_device_names.py enforces it). Drop the legacy
entry here in a later release. The mDNS host GrindByWeight.local is unrelated and unchanged.
"""

DEFAULT_DEVICE_NAME = "jaapp-gbw"
LEGACY_DEVICE_NAME = "GrindByWeight"
DEVICE_NAMES = (DEFAULT_DEVICE_NAME, LEGACY_DEVICE_NAME)  # preference order


def candidate_names(requested: str = DEFAULT_DEVICE_NAME) -> tuple:
    """Names to look for when the user asked for `requested`.

    Only the default name (always passed by tools/grinder.py) expands to all known names, the
    current one first. Any other name, including the legacy name, is matched exactly, so
    --device <legacy name> targets a board on older firmware.
    """
    if requested == DEFAULT_DEVICE_NAME:
        return DEVICE_NAMES
    return (requested,)


def pick_device(requested, named_devices):
    """Return the item of `named_devices` [(name, item), ...] to use, or None.

    Names are tried in candidate_names() order, so a board on the new name wins over one on the old.
    """
    for wanted in candidate_names(requested):
        for name, item in named_devices:
            if name == wanted:
                return item
    return None


def is_grinder_name(name) -> bool:
    """Scan filter: a known grinder name, or any name containing "grind" (custom names)."""
    if not name:
        return False
    return name in DEVICE_NAMES or "grind" in name.lower()
