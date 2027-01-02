"""Sets exhibit_voting_allowed on the showcase pedestals of Avant Gardens, Nimbus Station and Gnarled Forest.

    python set_showcase_voting.py <.../res/maps/01_Live_Maps>            only shows what would change
    python set_showcase_voting.py <.../res/maps/01_Live_Maps> --apply    changes the files

The client and the server each read their own copy of a level, so run it on both. Only the digit of that one setting
changes, and the group of two pedestals (see REGROUP), so file sizes stay the same. The original is kept next to each file as <name>.pre-voting.bak. Nothing is
written unless every pedestal below is found exactly once.
"""
import os
import shutil
import struct
import sys

# file: {(instance name, LOT, x, z): voting}
LEVELS = {
    'Avant_Gardens/nd_avant_gardens_2_battlefield.lvl': {
        ('BattyShowcase', 6815, 236, -159): 1,
        ('DinoShowcase', 6406, -387, -47): 1},
    'Avant_Gardens/nd_avant_gardens_3_monument.lvl': {
        ('tShowcase', 6815, 65, 177): 1,
        ('MonShowcase', 6406, -19, 192): 0},  # buried under the monument
    'Avant_Gardens/nd_avant_gardens_4_launch.lvl': {
        ('sShowcase', 6815, 432, 139): 1,
        ('RocShowcase', 6406, 392, 136): 0},  # buried under the terrain
    # Two pedestals per challenge: the one by the build area takes models and shows the bricks, the other has the voting.
    'Nimbus_Station/nd_nimbus_station_8_brick_annex.lvl': {
        ('DuckShowcase01', 6406, -398, 17): 0,
        ('DuckShowcase01', 6406, -420, 17): 1,
        ('Brick Annex Showcase', 6406, -298, 118): 1},
    'Gnarled_Forest/nd_gnarled_forest_15_battle.lvl': {
        ('IdolShowcase', 6406, -271, -19): 0,
        ('IdolShowcase', 6406, -425, 60): 1},
    'Gnarled_Forest/nd_gnarled_forest.lvl': {('BatShowcase', 6406, 306, 435): 1},
    'Gnarled_Forest/nd_gnarled_forest_2_pirateship.lvl': {('SkullShowcase', 6406, 339, -115): 1},
    'Gnarled_Forest/nd_gnarled_forest_7_junction.lvl': {('ElephantShowcase', 6406, -281, 373): 1},
    'Gnarled_Forest/nd_gnarled_forest_9_start.lvl': {('TurtleShowcase', 6406, -222, -291): 1},
}
# The duck operator (LOT 7147) hands models to every pedestal in its group. The client then measures the distance to the
# operator instead of the pedestal, until the zone is left, and drops clicks made too far from the operator without a word.
# So the pedestals with voting leave the group. The duck pedestal by the build area stays in it and gets the models.
REGROUP = {
    ('DuckShowcase01', 6406, -420, 17),
    ('Brick Annex Showcase', 6406, -298, 118)}
OLD_GROUP = 'groupID=0:DuckShowcaseNPC;'
NEW_GROUP = 'groupID=0:DuckShowcasePub;'

KEY = 'exhibit_voting_allowed=7:'.encode('utf-16le')


def pedestals(data):
    """(name, LOT, x, z, offset of the voting digit, settings' start and end) of every object with the setting."""
    at = data.find(KEY)
    while at >= 0:
        # The object's settings are a u32 character count and UTF-16 text, 52 bytes into the object, then a u32 0.
        for start in range(at, max(at - 12000, 56), -2):
            length = struct.unpack_from('<I', data, start - 4)[0]
            end = start + 2 * length
            if not at < end <= at + 12000 or data[end:end + 4] != bytes(4):
                continue
            text = data[start:end].decode('utf-16le', 'replace')
            if not text.isprintable() and any(ord(c) < 9 for c in text):
                continue
            settings = dict(line.split('=', 1) for line in text.splitlines() if '=' in line)
            lot = struct.unpack_from('<I', data, start - 48)[0]
            x, _, z = struct.unpack_from('<3f', data, start - 36)
            yield settings['exhibit_instance_name'][2:], lot, round(x), round(z), at + len(KEY), start, end
            break
        else:
            raise ValueError(f'no object found around offset {at:#x}')
        at = data.find(KEY, at + 1)


def main():
    if len(sys.argv) not in (2, 3) or (len(sys.argv) == 3 and sys.argv[2] != '--apply'):
        sys.exit(__doc__)
    root = sys.argv[1]
    changes = {}
    for name, wanted in LEVELS.items():
        path = os.path.join(root, name)
        data = bytearray(open(path, 'rb').read())
        found = list(pedestals(bytes(data)))
        changed = False
        for (instance, lot, x, z), voting in wanted.items():
            hits = [p for p in found if p[:2] == (instance, lot) and abs(p[2] - x) <= 2 and abs(p[3] - z) <= 2]
            if len(hits) != 1:
                sys.exit(f'{path}: {instance} at {x}, {z} found {len(hits)} times; nothing was changed')
            offset = hits[0][4]
            old = data[offset:offset + 2].decode('utf-16le')
            if old not in '01':
                sys.exit(f'{path}: {instance} has voting {old!r}; nothing was changed')
            print(f'{name}: {instance} at {x}, {z}: {old} -> {voting}')
            if old != str(voting):
                data[offset:offset + 2] = str(voting).encode('utf-16le')
                changed = True
            if (instance, lot, x, z) in REGROUP:
                start, end = hits[0][5:7]
                settings = data[start:end].decode('utf-16le')
                if settings.count(OLD_GROUP) == 1:
                    print(f'    group {OLD_GROUP[10:]} -> {NEW_GROUP[10:]}')
                    data[start:end] = settings.replace(OLD_GROUP, NEW_GROUP).encode('utf-16le')
                    changed = True
                elif settings.count(NEW_GROUP) != 1:
                    sys.exit(f'{path}: {instance} is not in the expected group; nothing was changed')
        if changed:
            changes[path] = data

    if len(sys.argv) == 2:
        print(f'\n{len(changes)} file(s) would change. Add --apply to change them.')
        return
    for path, data in changes.items():
        if not os.path.exists(path + '.pre-voting.bak'):
            shutil.copy2(path, path + '.pre-voting.bak')
        with open(path, 'wb') as f:
            f.write(data)
    print(f'\n{len(changes)} file(s) changed.')


main()
