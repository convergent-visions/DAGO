#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(git rev-parse --show-toplevel)"
cd "$REPO_ROOT"

install_pre_commit_cli() {
    if command -v pre-commit >/dev/null 2>&1; then
        return 0
    fi

    if python3 -m pre_commit --version >/dev/null 2>&1; then
        return 0
    fi

    echo "pre-commit not found; attempting installation..."

    if command -v uv >/dev/null 2>&1; then
        uv tool install pre-commit
        export PATH="$HOME/.local/bin:$PATH"
        return 0
    fi

    if command -v pipx >/dev/null 2>&1; then
        pipx install pre-commit
        export PATH="$HOME/.local/bin:$PATH"
        return 0
    fi

    if command -v python3 >/dev/null 2>&1; then
        if python3 -m pip install --user pre-commit; then
            export PATH="$HOME/.local/bin:$PATH"
            return 0
        fi
    fi

    cat >&2 <<'EOF'
Error: Could not install pre-commit automatically.
Install it manually (e.g. `uv tool install pre-commit`, `pipx install pre-commit`,
or `pip install pre-commit` inside a virtual environment) and re-run ./scripts/setup.sh.
EOF
    exit 1
}

run_pre_commit() {
    if command -v pre-commit >/dev/null 2>&1; then
        pre-commit "$@"
    else
        python3 -m pre_commit "$@"
    fi
}

install_pre_commit_cli

echo "Installing git pre-commit hook and initializing hook environments..."
run_pre_commit install --install-hooks

echo "Development setup complete."
