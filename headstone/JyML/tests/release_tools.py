"""Verify the offline release test toolchain and resolve browser executables."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


PINS = Path(__file__).with_name('release-tools.json')


def executable(label, *names):
    for name in names:
        if name:
            found = shutil.which(name)
            if found:
                return found
    raise RuntimeError(f'release check requires {label}; tried {", ".join(filter(None, names))}')


def require_version(name, path, pattern, expected):
    version = subprocess.run([path, '--version'], check=True, capture_output=True,
                             text=True, timeout=20)
    match = re.search(pattern, version.stdout, re.MULTILINE)
    found = match[1] if match else version.stdout.strip()
    if found != expected:
        raise RuntimeError(f'{name}: release check requires {expected}; {path} reported {found!r}')
    print(f'{name} {found} ({path})', flush=True)


def release_environment():
    pins = json.loads(PINS.read_text(encoding='utf-8'))
    env = dict(os.environ)
    env.pop('PYTHONPATH', None)
    env.pop('AM8_TARGETS', None)
    firefox = env.get('JYML_FIREFOX')
    chromium = env.get('JYML_CHROMIUM')
    env['JYML_FIREFOX'] = executable('Firefox', firefox or 'firefox')
    env['JYML_CHROMIUM'] = executable(
        'Chromium', *([chromium] if chromium else [
            'chromium', 'chromium-browser', 'google-chrome', '/opt/google/chrome/google-chrome',
        ]),
    )
    tools = (
        ('python', sys.executable, r'^Python (\S+)'),
        ('node', executable('Node', 'node'), r'^v(\S+)'),
        ('firefox', env['JYML_FIREFOX'], r'Firefox (\S+)'),
        ('chromium', env['JYML_CHROMIUM'], r'(?:Chromium|Chrome) (\d+(?:\.\d+)+)'),
        ('nvim', executable('Neovim', 'nvim'), r'^NVIM v(\S+)'),
        ('bat', executable('bat', 'bat'), r'^bat (\S+)'),
    )
    for name, path, pattern in tools:
        require_version(name, path, pattern, pins[name])
    return env


if __name__ == '__main__':
    try:
        release_environment()
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        raise SystemExit(str(error))
