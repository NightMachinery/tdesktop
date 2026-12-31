#!/bin/bash
# Restart the installed Purple Telegram once the Mac has been idle long enough.
#
# Usage: purple/restart_when_idle.sh [idle-minutes]   (default 15)
#
# Run it detached right after installing a new bundle into /Applications:
#   nohup purple/restart_when_idle.sh >/tmp/purple-restart.log 2>&1 </dev/null &
#
# It targets only processes running /Applications/Purple Telegram.app (never a
# stage or another Telegram client), asks them to quit the normal way, and
# reopens that exact bundle. If Purple is not running, or the owner restarts it
# first, it exits without doing anything.
set -euo pipefail

idle_minutes="${1:-15}"
app="/Applications/Purple Telegram.app"
binary="${app}/Contents/MacOS/Purple Telegram"

purple_pids() {
	/bin/ps -Ao pid=,comm= | /usr/bin/awk -v b="${binary}" \
		'{ pid = $1; sub(/^ *[0-9]+ +/, ""); if ($0 == b) print pid }'
}

idle_seconds() {
	/usr/sbin/ioreg -c IOHIDSystem \
		| /usr/bin/awk '/HIDIdleTime/ && !seen { print int($NF / 1000000000); seen = 1 }'
}

stamp() { /bin/date '+%F %T'; }

original="$(purple_pids)"
if [[ -z "${original}" ]]; then
	echo "$(stamp) Purple is not running; nothing to restart."
	exit 0
fi
echo "$(stamp) Waiting for ${idle_minutes} idle minutes to restart PID(s) ${original//$'\n'/ }."

while :; do
	if [[ "$(purple_pids)" != "${original}" ]]; then
		echo "$(stamp) Purple was restarted or quit by someone else; done."
		exit 0
	fi
	idle="$(idle_seconds)"
	if (( idle >= idle_minutes * 60 )); then
		break
	fi
	/bin/sleep $(( idle_minutes * 60 - idle > 30 ? 30 : idle_minutes * 60 - idle ))
done

echo "$(stamp) Idle for ${idle} s; asking Purple to quit."
# Quits the same way the Dock does. A shell that outlived the desktop login it
# came from sees no running apps, so Hammerspoon, which belongs to the current
# login, is asked next.
ask_to_quit() {
	local answer hs
	answer="$(/usr/bin/osascript -l JavaScript -e "ObjC.import('AppKit');
		const a = \$.NSRunningApplication.runningApplicationWithProcessIdentifier($1);
		let answer = 'unseen';
		if (a && !a.isNil()) { a.terminate; answer = 'asked'; }
		answer;" 2>/dev/null || true)"
	[[ "${answer}" == "asked" ]] && return 0
	hs="$(command -v hs || true)"
	[[ -n "${hs}" ]] || hs="${HOME}/bin/hs"
	[[ -x "${hs}" ]] || return 1
	answer="$("${hs}" -t 10 -q -c "local a = hs.application.applicationForPID($1)
		if a then a:kill() end
		return a and 'asked' or 'unseen'" 2>/dev/null </dev/null || true)"
	[[ "${answer}" == *asked* ]]
}

for pid in ${original}; do
	if ! ask_to_quit "${pid}"; then
		echo "$(stamp) This shell cannot see PID ${pid} as an app; leaving it running."
		exit 1
	fi
done

for _ in $(seq 1 60); do
	[[ -z "$(purple_pids)" ]] && break
	/bin/sleep 1
done
if [[ -n "$(purple_pids)" ]]; then
	echo "$(stamp) Purple did not quit within 60 s; leaving it running."
	exit 1
fi

/usr/bin/open "${app}"
/bin/sleep 5
echo "$(stamp) Relaunched; PID(s) $(purple_pids | /usr/bin/tr '\n' ' ')"
