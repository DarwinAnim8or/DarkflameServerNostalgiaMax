#!/usr/bin/env python3
"""Client half of migrations/cdserver/8_gf_tiki_restored.sql: adds zone 1304, Gnarled Forest with the cut tiki area put
back (res/maps/Max/tiki_restored).

Usage: python patch_gf_tiki_zone.py <client>/res/ivantest.xml
Writes <file>.bak-tiki-zone first. Running it twice changes nothing.
"""
import os
import re
import shutil
import sys

ROW = (b'<row DisplayDescription="Gnarled Forest (Tiki Restored)" ghostdistance="200" population_hard_cap="60" '
       b'population_soft_cap="50" scriptID="852" zoneID="1304" zoneName="Max/tiki_restored/nd_gnarled_forest.luz" />')


def main(path):
    with open(path, "rb") as f:
        data = f.read()

    start = data.index(b'<table name="ZoneTable">')
    end = data.index(b"</table>", start)
    table = data[start:end]

    if re.search(rb'\szoneID="1304"', table):
        print("already patched: " + path)
        return

    # Rows are sorted by zone id, so it goes right after 1303.
    rows = re.findall(rb'[ \t]*<row [^\n]*\szoneID="1303"[^\n]*\n', table)
    if len(rows) != 1:
        sys.exit("expected one ZoneTable row for 1303, found %d" % len(rows))

    indent = rows[0][:rows[0].index(b"<")]
    newline = b"\r\n" if rows[0].endswith(b"\r\n") else b"\n"
    table = table.replace(rows[0], rows[0] + indent + ROW + newline)

    backup = path + ".bak-tiki-zone"
    if not os.path.exists(backup):
        shutil.copy2(path, backup)
    with open(path, "wb") as f:
        f.write(data[:start] + table + data[end:])
    print("patched: " + path)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
