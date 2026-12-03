"""What the commands of ci.py share."""

import logging
import os
import platform
import shlex
import subprocess
import sys
import time

from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Optional

script_dir = Path(__file__).parent.absolute()
root_dir = script_dir.parent.parent
tmp_dir = root_dir / ".tmp"


logging.basicConfig(
    level=logging.INFO,
    format='%(asctime)s [%(levelname)s] %(message)s',
    datefmt='%Y-%m-%d %H:%M:%S',
)
logger = logging.getLogger(__name__)


def command(name: str, help: Optional[str] = None):
    """Decorator to register a function as a CLI command."""

    def decorator(func: Callable):
        func._cli_command = name
        func._cli_help = help
        return func

    return decorator


def argument(*name_or_flags, **kwargs):
    """Decorator to register an argument for a CLI command."""

    def decorator(func: Callable):
        if not hasattr(func, "_cli_args"):
            func._cli_args = []
        # Store in reverse order because decorators are applied bottom-to-top
        func._cli_args.insert(0, (name_or_flags, kwargs))
        return func

    return decorator


@dataclass
class CiContext:
    """Shared state and platform-specific configuration for CI operations."""

    arch: str
    compiler: str
    config: str
    release_version: str
    repo: str
    build_folder_base: Path

    system: str = platform.system()

    @property
    def is_windows(self) -> bool:
        return self.system == 'Windows'

    @property
    def is_mac(self) -> bool:
        return self.system == 'Darwin'

    @property
    def is_linux(self) -> bool:
        return self.system == 'Linux'

    @property
    def platform_label(self) -> str:
        if self.is_windows:
            return f'windows-{self.arch_label}'
        if self.is_mac:
            # Arch-neutral on purpose: this becomes the compile-time
            # RELEASE_PLATFORM string, which both slices of a universal
            # binary share.
            return 'mac-universal' if self.arch == 'universal' else 'mac'
        if self.is_linux:
            return f'linux-{self.arch}'
        return self.system.lower()

    @property
    def arch_label(self) -> str:
        if self.is_windows:
            return {'win32': 'x86', 'arm64': 'arm64'}.get(self.arch, 'x64')
        return self.arch

    @property
    def vcpkg_triplet(self) -> str:
        return f'{self.arch_label}-windows'

    def get_binary_dir(self) -> Path:
        """Determines the correct binary folder path based on OS extraction logic."""
        if self.is_windows:
            return self.build_folder_base
        elif self.is_mac:
            binary_dir = (
                self.build_folder_base / "ZQuest Classic.app" / "Contents" / "Resources"
            )
        elif self.is_linux:
            binary_dir = self.build_folder_base / "bin"

        if binary_dir.exists():
            return binary_dir

        return self.build_folder_base


def run_cmd(cmd, env=None, cwd=None, shell=False, retry_delays=()):
    """Helper to run a subprocess command with logging and error handling.

    A non-zero exit is retried once per entry in `retry_delays`, sleeping that
    many seconds first, before the script exits with the command's code.
    """
    if isinstance(cmd, str) and not shell:
        cmd_str = cmd
        # posix=False helps preserve Windows paths if they contain backslashes
        is_posix = platform.system() != 'Windows'
        cmd = shlex.split(cmd, posix=is_posix)
    elif isinstance(cmd, list):
        cmd = [str(c) for c in cmd]
        cmd_str = shlex.join(cmd)
    else:
        cmd_str = str(cmd)

    logger.info(f"Running: {cmd_str}")
    retries = len(retry_delays)
    for attempt in range(retries + 1):
        try:
            subprocess.run(cmd, env=env, cwd=cwd, shell=shell, check=True)
            return
        except subprocess.CalledProcessError as e:
            if attempt < retries:
                delay = retry_delays[attempt]
                logger.warning(
                    f"Command failed with exit code {e.returncode}, retrying in "
                    f"{delay}s ({attempt + 1}/{retries}): {cmd_str}"
                )
                time.sleep(delay)
                continue
            logger.error(f"Command failed with exit code {e.returncode}: {cmd_str}")
            sys.exit(e.returncode)
        except OSError as e:
            logger.error(f"Failed to execute command: {e}")
            sys.exit(1)


def run_python_cmd(cmd, env=None, cwd=None, shell=False):
    """Helper to run a python command with -Xutf8."""
    prefix = [sys.executable, "-Xutf8"]
    if shell:
        prefix_str = " ".join(shlex.quote(p) for p in prefix)
        if isinstance(cmd, list):
            cmd = f"{prefix_str} {shlex.join([str(c) for c in cmd])}"
        else:
            cmd = f"{prefix_str} {cmd}"
    else:
        if isinstance(cmd, str):
            is_posix = platform.system() != 'Windows'
            cmd = shlex.split(cmd, posix=is_posix)
        cmd = prefix + [str(c) for c in cmd]

    return run_cmd(cmd, env=env, cwd=cwd, shell=shell)


# The GitHub API client (scripts/github_helpers.py). Its results are the parsed
# JSON of the REST API: workflow runs, jobs, artifacts and pull requests are
# dicts here.
def github_from_env():
    sys.path.append(str(root_dir / 'scripts'))
    from github_helpers import GitHub

    token = os.environ.get('GITHUB_TOKEN')
    if not token:
        logger.error("GITHUB_TOKEN environment variable is required.")
        sys.exit(1)
    return GitHub(token)


# Writes a pull request's one comment of a kind, which `marker` (an HTML
# comment) identifies: later runs edit it rather than piling up a new comment
# per push. With create=False, only an existing one is edited.
def find_pr_comment(gh, pr: dict, marker: str):
    # A pull request's comments are its issue's.
    for comment in gh.paginate(pr['comments_url']):
        # Only a comment of ours: anyone can write one that starts with the
        # marker, and the token cannot edit theirs.
        is_ours = (comment.get('user') or {}).get('type') == 'Bot'
        if is_ours and comment['body'] and comment['body'].startswith(marker):
            return comment
    return None


def upsert_pr_comment(gh, pr: dict, marker: str, body: str, create: bool = True):
    body = f'{marker}\n{body}'
    comment = find_pr_comment(gh, pr, marker)
    if comment:
        return gh.request('PATCH', comment['url'], json={'body': body}).json()
    if create:
        return gh.post(pr['comments_url'], {'body': body}).json()
    return None
