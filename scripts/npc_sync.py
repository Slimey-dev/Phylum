"""Compare where the server walks NPCs with where their clients should have them.

Reads the server's script-live.txt (the Lua trace; Instance::MoveObject and UpdateWalkers write the
lines below), splits it into sessions, and reports for each walking NPC how far the server's position
is from a model of its client, how far its goals hop when a walk is redirected (a pursuit's resend;
the old pursuit spun them 4-21 units around the hero), and how often it was sent a whole command
(ObjectPlayerMove) or a partial goal (LocomotionDataUnreliableUpdate). See docs/sync.md.

The file is appended to across server runs, and object ids start again at 1 in each run, so a gap of
more than 60 s between two lines starts a new session.

Lines read (time in ms first, then the kind):
  SPAWN object=N noun=X at=x,y,z ...    where it appeared
  POS object=N at=x,y,z speed=s left=d  the server's walked position, every 250 ms of a walk
  PARTIAL object=N at=x,y,z speed=s     a partial goal sent (0x95): the client walks there
  COMMAND object=N flags=0x... ...      a whole command sent (0x91)
  GOAL object=N goal=x,y,z from=x,y,z redirect=0|1
                                        where a walk the server started ends, where it began, and
                                        whether it took over from a walk under way (a pursuit's resend)
  STOP object=N at=x,y,z cause=...      a stop sent (0x91 flag 0x020): the client stops where it is
  TELEPORT object=N at=x,y,z cause=...  ObjectTeleport: the client is put there
  JUMP object=N from=... to=x,y,z ...   the client plays the jump; taken as landing at once
  NAV object=N route=mesh|offmesh|nopath layer=L points=K length=... straight=... goalOff=...
                                        how a walk was planned on the navmesh (counted per object;
                                        only on levels with a mesh)
  PLAYER left=1 clients=N                a client left (Server::RemoveClient). With no client left
                                        nothing is sent any more, so the report ends there unless
                                        --after-exit is given (the instance walks its NPCs on)
  LEVEL complete                        the level ended; shown in the report

The client model: each NPC walks straight at the latest speed toward the latest partial goal it was
sent, from where it appeared, as the client's mover walks every creature but its own hero to its
partial goal (0x9ea1a0). A stop holds it where the model has it; a teleport or a jump puts it at
their point. The real client walks a navmesh path to the partial goal and avoids others; the
partial goal stays within about 0.75 s of walking ahead on the server's own path, so a straight
walk to it is close, but expect some distance in crowds.

  python3 -I scripts/npc_sync.py <script-live.txt> [--session last|all|N] [--object N] [--gap SECONDS] [--after-exit]
"""
import argparse
import math
import sys

KINDS = {'SPAWN', 'POS', 'PARTIAL', 'COMMAND', 'GOAL', 'STOP', 'TELEPORT', 'JUMP', 'NAV'}


def parse_vector(text):
    try:
        x, y, z = (float(v) for v in text.split(','))
        return (x, y, z)
    except ValueError:
        return None


def read_lines(path):
    """(time ms, kind, fields) for every trace line of a kind this script reads, in file order."""
    entries = []
    with open(path, encoding='utf-8', errors='replace') as handle:
        for line in handle:
            parts = line.split()
            if len(parts) < 2 or not parts[0].isdigit():
                continue
            time = int(parts[0])
            kind = parts[1]
            fields = {}
            for part in parts[2:]:
                if '=' in part:
                    key, value = part.split('=', 1)
                    fields.setdefault(key, value)
            entries.append((time, kind, fields))
    return entries


def split_sessions(entries, gap_ms):
    sessions = []
    current = []
    last = None
    for entry in entries:
        if last is not None and (entry[0] - last > gap_ms or entry[0] < last - gap_ms):
            sessions.append(current)
            current = []
        current.append(entry)
        last = entry[0]
    if current:
        sessions.append(current)
    return sessions


class ClientModel:
    """An NPC as its client walks it: straight toward the partial goal at the speed."""

    def __init__(self, time, position):
        self.time = time
        self.position = position
        self.goal = position
        self.speed = 0.0

    def advance(self, time):
        seconds = max(0.0, (time - self.time) / 1000.0)
        self.time = max(self.time, time)
        dx = self.goal[0] - self.position[0]
        dy = self.goal[1] - self.position[1]
        length = math.hypot(dx, dy)
        step = min(length, self.speed * seconds)
        if length > 0 and step > 0:
            ratio = step / length
            self.position = (self.position[0] + dx * ratio, self.position[1] + dy * ratio,
                             self.position[2] + (self.goal[2] - self.position[2]) * ratio)


def percentile(values, fraction):
    if not values:
        return float('nan')
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, int(len(ordered) * fraction))]


def ground(a, b):
    return math.hypot(a[0] - b[0], a[1] - b[1])


def analyse(session, only_object=None):
    nouns = {}
    walkers = set()
    for time, kind, fields in session:
        if kind == 'SPAWN' and 'object' in fields:
            nouns[fields['object']] = fields.get('noun', '-')
        if kind in ('POS', 'PARTIAL') and 'object' in fields:
            walkers.add(fields['object'])
    if only_object is not None:
        walkers &= {str(only_object)}

    report = {}
    models = {}
    for time, kind, fields in session:
        if kind not in KINDS:
            continue
        oid = fields.get('object')
        if oid not in walkers:
            continue
        stats = report.setdefault(oid, {'gaps': [], 'goals': [], 'hops': [], 'commands': 0, 'partials': [], 'pos': [],
                                        'stops': 0, 'teleports': 0, 'routes': {}})
        if kind == 'NAV':
            # How each walk was planned: mesh (along the navmesh) or a straight fallback.
            route = fields.get('route', '?')
            stats['routes'][route] = stats['routes'].get(route, 0) + 1
            continue
        model = models.get(oid)
        point = parse_vector(fields.get('at', fields.get('to', fields.get('goal', ''))))
        if model is None:
            # The first position known: where it appeared, where its first walk started, or the first
            # place the server had it.
            start = parse_vector(fields['from']) if kind == 'GOAL' and 'from' in fields else point
            if kind in ('SPAWN', 'GOAL', 'POS', 'STOP', 'TELEPORT') and start:
                model = models[oid] = ClientModel(time, start)
            else:
                continue
        model.advance(time)
        if kind == 'SPAWN' and point:
            model.position = model.goal = point
        elif kind == 'POS' and point:
            stats['pos'].append(time)
            stats['gaps'].append(ground(point, model.position))
            model.speed = float(fields.get('speed', model.speed))
        elif kind == 'PARTIAL' and point:
            stats['partials'].append(time)
            model.goal = point
            model.speed = float(fields.get('speed', model.speed))
        elif kind == 'COMMAND':
            stats['commands'] += 1
        elif kind == 'GOAL' and point:
            # A hop is only measured between a goal and the redirect that replaced it: a new walk (the
            # next wander leg) is not a hop.
            if fields.get('redirect') == '1' and stats['goals']:
                stats['hops'].append(ground(point, stats['goals'][-1]))
            stats['goals'].append(point)
        elif kind == 'STOP':
            stats['stops'] += 1
            model.goal = model.position
            if point:
                stats['gaps'].append(ground(point, model.position))
        elif kind in ('TELEPORT', 'JUMP') and point:
            stats['teleports'] += kind == 'TELEPORT'
            model.position = model.goal = point
    return nouns, report


def describe(values, unit=''):
    if not values:
        return 'none'
    return 'median {:.2f}{u} p90 {:.2f}{u} max {:.2f}{u}'.format(
        percentile(values, 0.5), percentile(values, 0.9), max(values), u=unit)


def cut_at_exit(session):
    """The session up to the last client leaving (PLAYER left=1 clients=0), and that time or None."""
    for position, (time, kind, fields) in enumerate(session):
        if kind == 'PLAYER' and fields.get('left') == '1' and fields.get('clients', '0') == '0':
            return session[:position + 1], time
    return session, None


def print_session(index, session, only_object, after_exit=False):
    start, end = session[0][0], session[-1][0]
    print('== session {} ({} lines, {:.0f} s, game time {}..{})'.format(index, len(session), (end - start) / 1000.0, start, end))
    level = next((time for time, kind, fields in session if kind == 'LEVEL' and 'seconds' in fields), None)
    if level is not None:
        print('  level complete at +{:.1f} s'.format((level - start) / 1000.0))
    if not after_exit:
        session, left = cut_at_exit(session)
        if left is not None:
            print('  client left at +{:.1f} s; the {:.0f} s after it are not read (--after-exit reads them)'.format(
                (left - start) / 1000.0, (end - left) / 1000.0))
    nouns, report = analyse(session, only_object)
    if not report:
        print('  no walking NPCs (no POS or PARTIAL lines; the server is older than the NPC walk tracing?)')
        return
    all_gaps, all_hops = [], []
    total_commands = total_partials = 0
    all_routes = {}
    for oid in sorted(report, key=int):
        stats = report[oid]
        gaps = stats['gaps']
        hops = stats['hops']
        partials = stats['partials']
        intervals = [b - a for a, b in zip(partials, partials[1:])]
        walking = (stats['pos'][-1] - stats['pos'][0]) / 1000.0 if len(stats['pos']) > 1 else 0.0
        all_gaps += gaps
        all_hops += hops
        total_commands += stats['commands']
        total_partials += len(partials)
        over = 100.0 * sum(g > 3 for g in gaps) / len(gaps) if gaps else 0.0
        print('  object {:>4} {:<26} server-client {} >3u {:3.0f}% (n={})'.format(
            oid, nouns.get(oid, '-')[:26], describe(gaps), over, len(gaps)))
        print('       redirect hops {} (n={}); walks {} commands {} partials {} (min gap {} ms) over {:.1f} s walking; stops {} teleports {}'.format(
            describe(hops), len(hops), len(stats['goals']), stats['commands'], len(partials), min(intervals) if intervals else '-',
            walking, stats['stops'], stats['teleports']))
        if stats['routes']:
            print('       routes ' + ' '.join('{} {}'.format(k, v) for k, v in sorted(stats['routes'].items())))
        for route, count in stats['routes'].items():
            all_routes[route] = all_routes.get(route, 0) + count
    over = 100.0 * sum(g > 3 for g in all_gaps) / len(all_gaps) if all_gaps else 0.0
    print('  all: server-client {} >3u {:.0f}% (n={}); redirect hops {}; commands {} partials {}'.format(
        describe(all_gaps), over, len(all_gaps), describe(all_hops), total_commands, total_partials))
    if all_routes:
        print('  routes (NAV): ' + ' '.join('{} {}'.format(k, v) for k, v in sorted(all_routes.items())))


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('trace', help='script-live.txt')
    parser.add_argument('--session', default='last', help='last (default), all, or a session number from 1')
    parser.add_argument('--object', type=int, help='only this object id')
    parser.add_argument('--gap', type=float, default=60.0, help='seconds between lines that start a new session')
    parser.add_argument('--after-exit', action='store_true', help='also read the lines after the last client left')
    args = parser.parse_args()

    sessions = split_sessions(read_lines(args.trace), int(args.gap * 1000))
    if not sessions:
        print('no trace lines in', args.trace)
        return 1
    print('{} sessions in {}'.format(len(sessions), args.trace))
    if args.session == 'all':
        chosen = list(enumerate(sessions, 1))
    elif args.session == 'last':
        chosen = [(len(sessions), sessions[-1])]
    else:
        number = int(args.session)
        if not 1 <= number <= len(sessions):
            print('no session', number)
            return 1
        chosen = [(number, sessions[number - 1])]
    for index, session in chosen:
        print_session(index, session, args.object, args.after_exit)
    return 0


if __name__ == '__main__':
    sys.exit(main())
