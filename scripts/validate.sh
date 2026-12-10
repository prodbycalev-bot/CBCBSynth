#!/usr/bin/env bash
# Runs the external format validators against built artefacts.
#
# Used by CI and locally, so a local failure is the same failure CI reports. Each validator is
# skipped with a message, not silently, when its binary is absent or the artefact was not built for
# this platform — a validator that quietly does nothing is worse than no validator.
#
#   ./scripts/validate.sh [build-dir]        # defaults to build/dev-debug
#
# Environment:
#   PLUGINVAL        path to the pluginval binary       (default: found on PATH)
#   CLAP_VALIDATOR   path to the clap-validator binary  (default: found on PATH)
#   STRICTNESS       pluginval strictness level         (default: 10, the brief's requirement)

set -uo pipefail

BUILD_DIR="${1:-build/dev-debug}"
STRICTNESS="${STRICTNESS:-10}"
PLUGINVAL="${PLUGINVAL:-$(command -v pluginval || true)}"
CLAP_VALIDATOR="${CLAP_VALIDATOR:-$(command -v clap-validator || true)}"

ARTEFACTS=$(find "${BUILD_DIR}" -type d -name "Relic_artefacts" -print -quit 2>/dev/null)
if [[ -z "${ARTEFACTS}" ]]; then
    echo "validate.sh: no Relic_artefacts under ${BUILD_DIR}; build first." >&2
    exit 1
fi

# JUCE nests artefacts under the configuration name for multi-config generators and not for
# single-config ones, so search rather than assume a path.
status=0
ran=0

run_pluginval() {
    local plugin="$1"
    if [[ -z "${PLUGINVAL}" ]]; then
        echo "SKIP pluginval ($(basename "${plugin}")): binary not found. Set PLUGINVAL=/path/to/pluginval."
        return 0
    fi
    echo "--- pluginval --strictness-level ${STRICTNESS} on $(basename "${plugin}")"
    # pluginval opens an editor, so it needs a display. On a headless Linux runner xvfb-run
    # supplies one; elsewhere run it directly.
    if [[ "$(uname)" == "Linux" ]] && command -v xvfb-run >/dev/null; then
        xvfb-run -a "${PLUGINVAL}" --strictness-level "${STRICTNESS}" --validate "${plugin}"
    else
        "${PLUGINVAL}" --strictness-level "${STRICTNESS}" --validate "${plugin}"
    fi
    local rc=$?
    ran=$((ran + 1))
    [[ ${rc} -eq 0 ]] || { echo "FAIL pluginval: $(basename "${plugin}") (exit ${rc})"; status=1; }
    return 0
}

run_clap_validator() {
    local plugin="$1"
    if [[ -z "${CLAP_VALIDATOR}" ]]; then
        echo "SKIP clap-validator ($(basename "${plugin}")): binary not found. Set CLAP_VALIDATOR=/path/to/clap-validator."
        return 0
    fi
    echo "--- clap-validator on $(basename "${plugin}")"
    if [[ "$(uname)" == "Linux" ]] && command -v xvfb-run >/dev/null; then
        xvfb-run -a "${CLAP_VALIDATOR}" validate "${plugin}"
    else
        "${CLAP_VALIDATOR}" validate "${plugin}"
    fi
    local rc=$?
    ran=$((ran + 1))
    [[ ${rc} -eq 0 ]] || { echo "FAIL clap-validator: $(basename "${plugin}") (exit ${rc})"; status=1; }
    return 0
}

while IFS= read -r p; do run_pluginval "$p"; done < <(find "${ARTEFACTS}" -maxdepth 3 -name "*.vst3" -print)
while IFS= read -r p; do run_pluginval "$p"; done < <(find "${ARTEFACTS}" -maxdepth 3 -name "*.component" -print)
while IFS= read -r p; do run_clap_validator "$p"; done < <(find "${ARTEFACTS}" -maxdepth 3 -name "*.clap" -print)

if [[ ${ran} -eq 0 ]]; then
    echo "validate.sh: no validator ran. This is not a pass." >&2
    exit 2
fi

[[ ${status} -eq 0 ]] && echo "validate.sh: ${ran} validator run(s) passed."
exit ${status}
