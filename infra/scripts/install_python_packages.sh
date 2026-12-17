#!/bin/bash

# Installs one group of the Python packages locked in uv.lock (see pyproject.toml)
# into the active virtual environment, first installing uv if it is not on PATH.
# Unlike `uv sync`, this never removes other packages from the environment.
#
#   source venv/bin/activate
#   bash infra/scripts/install_python_packages.sh api-server

set -e

GROUP="$1"
ROOT_DIR="$( cd "$( dirname "${BASH_SOURCE[0]}" )/../.." && pwd )"

if [ -z "$GROUP" ]; then
	echo "usage: install_python_packages.sh <group>"
	exit 1
fi
if [ -z "$VIRTUAL_ENV" ]; then
	echo "activate a virtual environment first"
	exit 1
fi

# uv goes in the environment too: uv pip install only adds packages, so it
# never removes itself.
command -v uv > /dev/null || pip install -q uv

# The environment's Python, whatever .python-version asks for.
export UV_PYTHON="$VIRTUAL_ENV/bin/python"

REQUIREMENTS="$(mktemp)"
trap 'rm -f "$REQUIREMENTS"' EXIT
export_lock() {
	uv export --project "$ROOT_DIR" --locked --only-group "$GROUP" -q -o "$REQUIREMENTS"
}
# A uv too old to read uv.lock is upgraded. That may put the new uv somewhere
# else on PATH (the environment, when the old one is system-wide), so bash has
# to forget where it found the old one.
export_lock || { pip install -q --upgrade uv && hash -r && export_lock; }
uv pip install -q -r "$REQUIREMENTS"
