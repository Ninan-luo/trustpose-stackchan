#!/usr/bin/env bash

set -euo pipefail

server_dir="$(cd "$(dirname "$0")" && pwd)"
cd "$server_dir"

if ! curl -fsS http://127.0.0.1:11434/api/version >/dev/null; then
    brew services start ollama
fi

curl -fsS http://127.0.0.1:11434/api/version >/dev/null

exec .venv/bin/python -m uvicorn run:app --host 0.0.0.0 --port 8001
