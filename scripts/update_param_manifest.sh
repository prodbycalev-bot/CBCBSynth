#!/usr/bin/env bash
# Regenerates resources/param_manifest.json from the live parameter registry.
#
# Run this ONLY when a parameter change is intended, and commit the result on its own so the diff
# is reviewable. A manifest change means host automation written by an earlier build may no longer
# mean the same thing — see CLAUDE.md "Parameters — the rules that bite".

set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
preset="${1:-dev-debug}"
tool="$repo_root/build/$preset/tools/relic_param_manifest"

# Always rebuild. Generating the manifest from a stale binary writes a snapshot that does not match
# the source tree, which is exactly the drift this file exists to catch.
cmake --build --preset "$preset" --target relic_param_manifest >/dev/null

if [[ ! -x "$tool" ]]; then
    echo "error: $tool was not produced by the build" >&2
    exit 1
fi

output="$repo_root/resources/param_manifest.json"
"$tool" > "$output.tmp"
mv "$output.tmp" "$output"

echo "Wrote $output"
git -C "$repo_root" --no-pager diff --stat -- "$output" || true
