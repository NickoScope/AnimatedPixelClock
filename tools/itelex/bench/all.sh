#!/bin/sh
# The whole trial on two running twins, one line a part. all.sh ADDRESS-OF-THIS-COMPUTER   (as the twins see it)
# Needs: the twins with the test build and their papers (clone.py gives them), road.py for both lines, the library's
# virtual_subscribers.py; TWIN_PIN; TWIN_TOOLS with grab.py and PYTHON with Pillow for the picture on the screen.
# OFFICE_PAPERS=1 when the Minitel's office was started with --papers.
H=$(cd "$(dirname "$0")" && pwd); A=${1:?the address of this computer}; P=${PYTHON:-python3}; bad=0
say() { printf '%-14s %s\n' "$1" "$2"; }
python3 "$H/clean.py" > /dev/null
r=$(python3 "$H/../check_itelex.py" 2>&1 | grep -E '^(FAIL|itelex)' | tr '\n' ' '); say "host" "$r"; echo "$r" | grep -q FAIL && bad=1
part() { n=$1; shift; r=$(python3 "$@" 2>&1 | tail -1); say "$n" "$r"; echo "$r" | grep -q "all well" || bad=1; }      # the folder's name may have spaces
part twins "$H/../twins.py" 127.0.0.1:8181 127.0.0.1:8281 "$A" 9234 9134
part many "$H/many.py" 5
part subscribers "$H/subscribers.py" "$A"
r=$($P -W ignore "$H/call.py" ${SHOTS:-} 2>&1 | grep -E '^(FAIL|call:|[A-Za-z]*(Error|Exception))' | tr '\n' ' '); say "call" "$r"; echo "$r" | grep -q "all well" || bad=1
[ $bad = 0 ] && echo "all: well" || echo "all: FAILED"
exit $bad
