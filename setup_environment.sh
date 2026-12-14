#!/bin/bash

export PRISM_QUANTA_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" &> /dev/null && pwd)"
export PRISM_QUANTA_WORKSPACE="${PRISM_QUANTA_WORKSPACE:-$(cd "$PRISM_QUANTA_ROOT/.." &> /dev/null && pwd)}"
export QUANTA_HOME="${QUANTA_HOME:-$HOME/.quanta}"
export QUANTA_BIN_DIR="${QUANTA_BIN_DIR:-$QUANTA_HOME/bin}"
export GLIA_HOME="${GLIA_HOME:-$HOME/.glia}"

# Add ~/.quanta/bin to PATH only if not already present
case ":$PATH:" in
    *":$QUANTA_BIN_DIR:"*) ;;
    *) export PATH="$QUANTA_BIN_DIR:$PATH" ;;
esac

if [ -f "$PRISM_QUANTA_ROOT/environment.txt" ]; then
    while IFS='=' read -r key value; do
        # Trim leading/trailing whitespace from key and value
        key=$(echo "$key" | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//')
        value=$(echo "$value" | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//')

        # Ignore comments and empty lines
        if [[ -n "$key" && ! "$key" =~ ^# ]]; then
            export "$key=$value"
        fi
    done < "$PRISM_QUANTA_ROOT/environment.txt"
fi
