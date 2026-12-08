#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
python3 - "${root}/Telegram/SourceFiles" <<'PY_CHECKS'
from pathlib import Path
import sys

sources = Path(sys.argv[1])
application = (sources / 'core/application.cpp').read_text()
services = (sources / 'purple/purple_app_services.cpp').read_text()
_, _, teardown = services.partition('void FinishAppServices() {\n')
teardown = teardown.partition('\n}')[0]
pulse = (sources / 'purple/purple_time_pulse.cpp').read_text()
checks = {
    'application stops Purple services before window teardown':
        'Application::~Application() {\n\tPurple::FinishAppServices();' in application,
    'service teardown finishes time pulse':
        '\tTimePulse::Finish();' in teardown.splitlines(),
    'time-pulse teardown destroys the reminder':
        'void Finish() {\n\tReminderInstance.reset();' in pulse,
    'reminder destruction cancels sampling and stops the glow':
        '\t\t_sampler.cancel();\n\t\tstop();\n\t}\n\n\tvoid preview(' in pulse,
    'stop cancels the frame timer':
        'void stop() {\n\t\t_frames.cancel();' in pulse,
    'sampling handles a missing application before doing any work':
        'void sample() {\n\t\tif (!Core::IsAppLaunched()) {' in pulse,
    'window lookup for frames and preview checks application lifetime':
        'Window::Controller *ActiveWindow() {\n\tif (!Core::IsAppLaunched()) {' in pulse,
}
failed = [name for name, passed in checks.items() if not passed]
if failed:
    sys.exit('FAIL: ' + '\nFAIL: '.join(failed))
print(f'{len(checks)}/{len(checks)} time-pulse teardown checks passed')
PY_CHECKS
work="$(mktemp -d "${TMPDIR:-/tmp}/purple-time-pulse.XXXXXX")"
trap 'rm -rf "${work}"' EXIT
clang++ -std=c++20 -Wall -Wextra -Werror -I"${root}/Telegram/SourceFiles" \
  "${root}/purple/test_time_pulse.cpp" -o "${work}/time-pulse"
"${work}/time-pulse"
