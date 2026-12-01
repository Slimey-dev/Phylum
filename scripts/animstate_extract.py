"""Extract which of the client's animation states may interrupt another, for the server.

The client plays an animation state by its definition in the text tables of Creatures.package (type
0x00339479, three files of "animstate <name> ... end" blocks). A state without
"shouldInterruptOthers true" does not start while another animation plays: the request is dropped.
Eighteen death states are like that (the Zelem spacetime family's, and every generic critical death
but the melee one), so a creature killed in the middle of its attack animation stood still instead
of falling. The server sends those deaths again until they can start (game/animstates.h), and needs
to know which states they are. This writes

  <serverdata>/animstate/states.tsv    one line per animstate: name, interruptOthers, interruptSelf (0 or 1)

A name defined more than once keeps its last definition, as a later table replaces an earlier one
(INFERRED). metaAnimStates are left out: they only choose among states.

Running again changes nothing. The file is written whole or not at all.

  python3 -I scripts/animstate_extract.py --game "<Darkspore folder>" [--data DIR] [--dry-run]
"""

import argparse
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from navmesh_extract import Package, write_bytes  # noqa: E402
from phase_gambits import DEFAULT_GAME  # noqa: E402

STATE_TABLE = 0x00339479
BLOCK = re.compile(r"^[ \t]*animstate[ \t]+(\S+)(.*?)^[ \t]*end\b", re.S | re.I | re.M)


def flag(body, name):
    found = re.search(r"^[ \t]*" + name + r"[ \t]+(\w+)", body, re.I | re.M)
    return 1 if found and found.group(1).lower() == "true" else 0


def parse(text):
    """{name: (interruptOthers, interruptSelf)} of one table's animstates, comments removed."""
    text = re.sub(r"#[^\n]*", "", text)
    return {name: (flag(body, "shouldInterruptOthers"), flag(body, "shouldInterruptSelf")) for name, body in BLOCK.findall(text)}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--game", default=DEFAULT_GAME, help="the Darkspore install folder")
    parser.add_argument("--package", help="unused, accepted as the other extraction scripts take it")
    parser.add_argument("--creatures", help="default: <game>/Data/Creatures.package")
    parser.add_argument("--data", help="default: <game>/DarksporeBin/Server/data/serverdata")
    parser.add_argument("--dry-run", action="store_true", help="report what would change and write nothing")
    arguments = parser.parse_args()
    arguments.creatures = arguments.creatures or os.path.join(arguments.game, "Data", "Creatures.package")
    arguments.data = arguments.data or os.path.join(arguments.game, "DarksporeBin", "Server", "data", "serverdata")

    try:
        package = Package(arguments.creatures)
        states = {}
        for kind, group, instance in sorted(package.entries):
            if kind == STATE_TABLE:
                states.update(parse(package.read(kind, group, instance).decode("latin-1")))
    except (OSError, ValueError, struct.error) as error:
        print(f"animstates: {error}", file=sys.stderr)
        return 1
    if not states:
        print("animstates: no animstate found in " + arguments.creatures, file=sys.stderr)
        return 1

    lines = [f"{name}\t{others}\t{own}\n" for name, (others, own) in sorted(states.items(), key=lambda item: item[0].lower())]
    path = os.path.join(arguments.data, "animstate", "states.tsv")
    if not arguments.dry_run:
        os.makedirs(os.path.dirname(path), exist_ok=True)
    changed = write_bytes(path, "".join(lines).encode("ascii"), arguments.dry_run)
    quiet = sum(1 for others, own in states.values() if not others and not own)
    print(f"animstates: {len(states)} states, {quiet} that interrupt nothing, {'written' if changed else 'unchanged'}")
    if arguments.dry_run:
        print("dry run: nothing was written")
    return 0


if __name__ == "__main__":
    sys.exit(main())
