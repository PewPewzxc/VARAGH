"""
PlatformIO pre-build script: inject git info into version defines.

  default (X3/X4): 1.1.0
  x4-pro, x4-classic: 1.1.0-x4-pro, 1.1.0-x4-classic
  *debug: 1.1.0-<branch>+<5-char-hash>

$CROSSINK_RELEASE_VERSION, when set, replaces the version in platformio.ini (not for debug).

Simulator environments set CROSSINK_VERSION directly in platformio.ini.
"""

import configparser
import os
import re
import subprocess
import sys


def warn(msg):
    print(f'WARNING [git_branch.py]: {msg}', file=sys.stderr)


def get_git_short_hash(project_dir, length=5):
    try:
        return subprocess.check_output(
            ['git', 'rev-parse', '--short', 'HEAD'],
            text=True, stderr=subprocess.PIPE, cwd=project_dir
        ).strip()[:length]
    except Exception as e:
        warn(f'Could not read git hash: {e}; hash will be "00000"')
        return '00000'


def run_git_value(project_dir, args, label):
    try:
        value = subprocess.check_output(
            ['git', *args],
            text=True, stderr=subprocess.PIPE, cwd=project_dir
        ).strip()
        # Strip characters that would break a C string literal
        return ''.join(c for c in value if c not in '"\\')
    except FileNotFoundError:
        warn(f'git not found on PATH; {label} suffix will be "unknown"')
        return 'unknown'
    except subprocess.CalledProcessError as e:
        warn(
            f'git command failed (exit {e.returncode}): '
            f'{e.stderr.strip()}; {label} suffix will be "unknown"'
        )
        return 'unknown'
    except OSError as e:
        warn(
            f'OS error reading git {label}: {e}; '
            f'{label} suffix will be "unknown"'
        )
        return 'unknown'
    except Exception as e:  # pylint: disable=broad-exception-caught
        warn(
            f'Unexpected error reading git {label}: {e}; '
            f'{label} suffix will be "unknown"'
        )
        return 'unknown'


def get_git_branch(project_dir):
    branch = run_git_value(
        project_dir, ['rev-parse', '--abbrev-ref', 'HEAD'], 'branch'
    )
    # Detached HEAD has no branch name.
    if branch == 'HEAD':
        return 'detached'
    return sanitize_version_component(branch)


def sanitize_version_component(value):
    value = value.strip()
    value = re.sub(r'[^A-Za-z0-9._-]+', '-', value)
    value = re.sub(r'-{2,}', '-', value)
    value = value.strip('-.')
    return value or 'unknown'


def get_git_short_sha(project_dir):
    return run_git_value(
        project_dir, ['rev-parse', '--short', 'HEAD'], 'short SHA'
    )


def get_git_dirty(project_dir):
    try:
        status = subprocess.check_output(
            ['git', 'status', '--porcelain', '--untracked-files=no'],
            text=True, stderr=subprocess.PIPE, cwd=project_dir
        )
        return '1' if status.strip() else '0'
    except Exception as e:  # pylint: disable=broad-exception-caught
        warn(f'Could not read git working-tree state: {e}; state will be "unknown"')
        return 'unknown'


def _read_ini(project_dir):
    ini_path = os.path.join(project_dir, 'platformio.ini')
    local_ini_path = os.path.join(project_dir, 'platformio.local.ini')
    config = configparser.ConfigParser()
    if os.path.isfile(ini_path):
        config_paths = [ini_path]
        if os.path.isfile(local_ini_path):
            # Match PlatformIO's local override convention: values from the
            # optional local file take precedence over the tracked config.
            config_paths.append(local_ini_path)
        config.read(config_paths)
    else:
        warn(f'platformio.ini not found at {ini_path}')
    return config


def get_crossink_version(project_dir):
    config = _read_ini(project_dir)
    if not config.has_option('crossink', 'version'):
        warn(
            'No [crossink] version in platformio.ini or platformio.local.ini; '
            'build version will be "0.0.0"'
        )
        return '0.0.0'
    return config.get('crossink', 'version')


def get_production_version(project_dir):
    release_version = os.environ.get('CROSSINK_RELEASE_VERSION')
    if release_version:
        return sanitize_version_component(release_version.lstrip('v'))
    return get_crossink_version(project_dir)


def get_hardware_version(project_dir, pioenv):
    base_version = get_production_version(project_dir)
    return base_version if pioenv == 'default' else f'{base_version}-{pioenv}'


def inject_version(env):
    project_dir = env['PROJECT_DIR']
    pioenv = env['PIOENV']
    # Keep build provenance separate from CROSSINK_VERSION: production versions
    # intentionally omit the source revision, while diagnostics need the base
    # commit and whether the compiled tree had tracked modifications.
    env.Append(CPPDEFINES=[
        ('CROSSINK_GIT_SHA', f'\\"{get_git_short_sha(project_dir)}\\"'),
        ('CROSSINK_GIT_DIRTY', f'\\"{get_git_dirty(project_dir)}\\"'),
    ])

    if pioenv in {'default', 'x4-pro', 'x4-classic'}:
        version_string = get_hardware_version(project_dir, pioenv)
    elif pioenv in {'debug', 'x4-pro-debug', 'x4-classic-debug'}:
        version_string = (
            f'{get_crossink_version(project_dir)}-{get_git_branch(project_dir)}+{get_git_short_hash(project_dir)}'
        )
        env.Append(CPPDEFINES=[('CROSSINK_BUILD_ENV', '\\"debug\\"'), 'CROSSINK_SHOW_SLEEP_BUILD_INFO'])
    else:
        return
    env.Append(CPPDEFINES=[('CROSSINK_VERSION', f'\\"{version_string}\\"')])
    print(f'VARAGH build version: {version_string}')


# PlatformIO/SCons entry point — Import and env are SCons builtins injected at runtime.
# When run directly with Python (e.g. for validation), a lightweight fake env is used
# so the git/version logic can be exercised without a full build.
try:
    Import('env')  # noqa: F821  # type: ignore[name-defined]
except NameError:
    class _Env(dict):
        def Append(self, **_): pass

    if '__file__' in globals():
        _project_dir = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    else:
        _project_dir = os.getcwd()
    inject_version(_Env({'PIOENV': 'default', 'PROJECT_DIR': _project_dir}))
else:
    inject_version(env)  # noqa: F821  # type: ignore[name-defined]
