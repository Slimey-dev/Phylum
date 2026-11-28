#!/usr/bin/env bash
# Builds the server and runs every check, printing a short summary, as scripts/windows/verify.ps1 does:
# the build, the unit tests, the script check with its flight and modifier tests, and the script
# contract check when a luac listing is given. The last line is "verify: PASS" or "verify: FAIL (step)".
#
#   scripts/linux/verify.sh [--game-bin DIR] [--listing FILE] [--jobs N] [--keep]
#
# --game-bin  the game's DarksporeBin folder (default: Steam's). Only read: the script check runs in a
#             temporary folder with a copy of Server/config.xml (AI_MOBS false) and a link to Server/data.
# --listing   a luac listing of every game script, for the contract check. Without it the check is
#             skipped: Linux has no luac for the game's 32-bit, float-number bytecode.
# --jobs      build jobs (default 5).
# --keep      keep the temporary folder after a pass (a failure always keeps it).
set -u

repo=$(cd "$(dirname "$0")/../.." && pwd)
game_bin=${HOME}/.local/share/Steam/steamapps/common/Darkspore/DarksporeBin
listing=
jobs=5
keep=0

while [ $# -gt 0 ]; do
	case "$1" in
		--game-bin) game_bin=$2; shift 2 ;;
		--listing) listing=$2; shift 2 ;;
		--jobs) jobs=$2; shift 2 ;;
		--keep) keep=1; shift ;;
		*) echo "Unknown argument: $1" >&2; exit 2 ;;
	esac
done

tmp=
fail() {
	echo "$2" >&2
	[ -n "$tmp" ] && echo "Check folder kept: $tmp"
	echo "verify: FAIL ($1)"
	exit 1
}

server_src=$repo/darkspore_server
[ -d "$game_bin/Server/data" ] || fail setup "No game data at $game_bin/Server/data"
[ -f "$game_bin/Server/config.xml" ] || fail setup "No config.xml at $game_bin/Server"

# 1. Build
cd "$server_src" || fail build "No $server_src"
export LDFLAGS="-Wl,--copy-dt-needed-entries"
mkdir -p build
if [ ! -f build/CMakeCache.txt ]; then
	cmake . -B build -DCMAKE_INSTALL_PREFIX=./AppDir/usr -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_CXX_FLAGS="-Wno-deprecated-declarations -Wno-narrowing" > build/configure-latest.log 2>&1 \
		|| fail build "Configure failed, see $server_src/build/configure-latest.log"
fi
if ! cmake --build build -j"$jobs" > build/build-latest.log 2>&1; then
	grep -E ' error|error:' build/build-latest.log | grep -v 'patch' | tail -n 6
	fail build "Build failed, see $server_src/build/build-latest.log"
fi
echo "Build done"

# 2. Unit tests
tests_out=$(./build/recap_tests 2>&1)
tests_exit=$?
echo "$tests_out" | grep 'test cases:' | sed 's/^\[doctest\] //'
[ $tests_exit -eq 0 ] || { echo "$tests_out" | grep -E 'ERROR|FAILED' | head -n 10; fail tests "Unit tests failed (exit $tests_exit)"; }

# 3. Script check, in a folder of its own
tmp=$(mktemp -d "${TMPDIR:-/tmp}/recap-verify.XXXXXX") || fail check "No temporary folder"
cp "$game_bin/Server/config.xml" "$tmp/config.xml"
# With mob AI on, some checks fail spuriously.
if grep -q 'key="AI_MOBS"' "$tmp/config.xml"; then
	sed -i 's|<config key="AI_MOBS" value="[^"]*"|<config key="AI_MOBS" value="false"|' "$tmp/config.xml"
else
	sed -i 's|</configs>|\t<config key="AI_MOBS" value="false" />\n</configs>|' "$tmp/config.xml"
fi
ln -s "$game_bin/Server/data" "$tmp/data"
cp build/recap_server-0.7.2 "$tmp/"
(cd "$tmp" && timeout 900 ./recap_server-0.7.2 --check-scripts > check.log 2>&1)
check_exit=$?
[ $check_exit -eq 0 ] || fail check "Script check exited with $check_exit, see $tmp/check.log"

# 4. The check's reports, as check-scripts.ps1 and verify.ps1 read them
report=$tmp/script-report.txt
combat=$tmp/script-combat.txt
flight=$tmp/script-flight.txt
modifier=$tmp/script-modifier.txt
for file in "$report" "$combat" "$flight" "$modifier"; do
	[ -f "$file" ] || fail check "No $(basename "$file")"
done

registered=$(grep -oE 'Game ability scripts: [0-9]+ registered' "$report" | grep -oE '[0-9]+' | head -n 1)
passed=$(grep -oE 'Abilities passed: [0-9]+ of [0-9]+' "$combat" | head -n 1 | sed 's/Abilities passed: //')
[ -n "$registered" ] || fail check "No registration count in the report"
[ -n "$passed" ] || fail check "No ability count in the report"
read -r base_registered base_passed < <(python3 -I -c '
import json, sys
baseline = json.load(open(sys.argv[1]))
print(baseline["registered"], baseline["abilitiesPassed"])' "$server_src/tests/script-baseline.json") \
	|| fail check "Cannot read tests/script-baseline.json"

flight_good=$(grep -c ' good' "$flight")
flight_wrong=$(grep -c ' wrong' "$flight")
echo "Scripts registered $registered (baseline $base_registered), abilities passed $passed (baseline $base_passed), flight tests $flight_good good, $flight_wrong wrong"
grep ' wrong' "$flight"

modifier_good=$(grep -cE '^MODIFIER .* good' "$modifier")
modifier_wrong=$(grep -cE '^MODIFIER .* wrong' "$modifier")
modifier_scripts=$(grep -E '^SCRIPTS ' "$modifier" | tr -d '\n')
echo "Modifier tests $modifier_good good, $modifier_wrong wrong. Modifier scripts: $modifier_scripts"
grep -E '^MODIFIER .* wrong' "$modifier"

thread_errors=$(grep -c 'LuaThread::' "$report")
[ "$thread_errors" -gt 0 ] && echo "Script thread errors: $thread_errors, see $report"

grep -q 'MATH good' "$combat" || fail check "Script maths test failed"
grep -q 'FLIGHT' "$flight" || fail flight "No flight tests ran"
[ "$flight_wrong" -eq 0 ] || fail flight "Projectile flight test failed"
passed_count=${passed%% *}
if [ "$registered" -lt "$base_registered" ] || [ "$passed_count" -lt "$base_passed" ]; then
	fail check "Script check got worse than the baseline"
fi
if [ "$registered" -gt "$base_registered" ] || [ "$passed_count" -gt "$base_passed" ]; then
	echo "Better than the baseline. Raise it in darkspore_server/tests/script-baseline.json."
fi

# 5. Script contract
if [ -n "$listing" ]; then
	python3 -I "$repo/scripts/script_contract.py" "$listing" "$tmp/script-api.txt" "$server_src/source/game" \
		"$tmp/script-contract.txt" || fail contract "Script contract check failed"
else
	echo "contract check skipped (no listing)"
fi

if [ $keep -eq 1 ]; then
	echo "Check folder kept: $tmp"
else
	# The link first, so nothing can reach into the game's data.
	rm -f "$tmp/data"
	rm -rf "$tmp"
fi
echo "verify: PASS"
