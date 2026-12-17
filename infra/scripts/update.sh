#!/bin/bash

SCRIPT_DIR="$( cd "$( dirname "${BASH_SOURCE[0]}" )" && pwd )"
cd "$SCRIPT_DIR"

cd /home/zc/ZQuestClassic
git fetch
git checkout main
git reset --hard origin/main

if [ ! -d ".venv" ]; then
	python -m venv .venv
fi
source .venv/bin/activate
bash infra/scripts/install_python_packages.sh docs

python infra/scripts/update_docs.py
