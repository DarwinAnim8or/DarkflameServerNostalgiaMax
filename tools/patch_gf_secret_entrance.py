#!/usr/bin/env python3
"""Client half of migrations/cdserver/7_gf_secret_entrance.sql: Renee offers and receives mission 381, and GF
survival (precondition 30) unlocks when it is complete. Also replaces the turn-in line's "stand on the pedestal"
placeholder, in MissionText and in <client>/locale/locale*.xml.

Usage: python patch_gf_secret_entrance.py <client>/res/ivantest.xml
Writes <file>.bak-secret-entrance first. Running it twice changes nothing.
"""
import glob
import os
import re
import shutil
import sys

CHANGES = (
    # table, row id, attributes to set
    (b"Missions", b"381", ((b"offer_objectID", b"6236"), (b"target_objectID", b"6236"))),
    (b"Preconditions", b"30", ((b"targetLOT", b"381"),)),
    (b"MissionText", b"381", ((b"ready_to_complete",
        b"Nice work. Use that Idol to play a Survival game. (Interact with the idol)"),)),
)

# Placeholder -> replacement, as they appear in the locale files (en_US and en_UW).
LOCALE_CHANGES = (
    (b"(Temp: Stand on the Pedestal)", b"(Interact with the idol)"),
    (b"(Temp: Stand on the Pedestaw)", b"(Intewact with the idow)"),
)


def patch_row(data, table, row_id, attrs):
    start = data.index(b'<table name="' + table + b'">')
    end = data.index(b"</table>", start)
    # Attribute by attribute: text values hold raw '>' from their <font> tags.
    rows = [row for row in re.finditer(rb'<row(?:\s+[\w.]+="[^"]*")*\s*/>', data[start:end])
            if re.search(rb'\sid="' + row_id + rb'"', row.group())]
    if len(rows) != 1:
        sys.exit("expected one %s row with id %s, found %d" % (table.decode(), row_id.decode(), len(rows)))

    old = rows[0].group()
    new = old
    for name, value in attrs:
        attr = name + b'="' + value + b'"'
        new, count = re.subn(rb"\s" + name + rb'="[^"]*"', b" " + attr, new)
        if count == 0:
            new = new[:-2].rstrip() + b" " + attr + b" />"

    at = start + rows[0].start()
    return data[:at] + new + data[at + len(old):]


def save(path, old, new):
    if new == old:
        print("already patched: " + path)
        return
    # Keep the first backup: it is the unpatched file.
    backup = path + ".bak-secret-entrance"
    if not os.path.exists(backup):
        shutil.copy2(path, backup)
    with open(path, "wb") as f:
        f.write(new)
    print("patched: " + path)


def main(path):
    with open(path, "rb") as f:
        data = f.read()

    patched = data
    for change in CHANGES:
        patched = patch_row(patched, *change)

    save(path, data, patched)

    client = os.path.dirname(os.path.dirname(os.path.abspath(path)))
    for locale in sorted(glob.glob(os.path.join(client, "locale", "locale*.xml"))):
        with open(locale, "rb") as f:
            text = f.read()
        new = text
        for old, replacement in LOCALE_CHANGES:
            new = new.replace(old, replacement)
        save(locale, text, new)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
