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
#   RELIC_VALIDATE_INSTALL_AU
#                    macOS only. Set to 1 to let this script install the built Audio Unit into
#                    ~/Library/Audio/Plug-Ins/Components so it can be validated. macOS loads an AU
#                    only through its component registry, which sees only those folders, so an AU
#                    left in the build tree cannot be validated at all. Off by default because on
#                    a developer's Mac it overwrites their installed copy; CI turns it on.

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

# An Audio Unit is validated twice: by Apple's auval, which is what Logic and GarageBand run before
# they will load it, and by pluginval. Both find the AU through the component registry, so it has to
# be installed first (see RELIC_VALIDATE_INSTALL_AU above).
run_audio_unit() {
    local built="$1"
    local name
    name=$(basename "${built}")

    if [[ "$(uname)" != "Darwin" ]]; then
        return 0
    fi

    if [[ "${RELIC_VALIDATE_INSTALL_AU:-0}" != "1" ]]; then
        echo "SKIP auval and pluginval (${name}): set RELIC_VALIDATE_INSTALL_AU=1 to install it into ~/Library/Audio/Plug-Ins/Components and validate it."
        return 0
    fi

    local plist="${built}/Contents/Info.plist"
    local type subtype manufacturer
    type=$(/usr/libexec/PlistBuddy -c "Print :AudioComponents:0:type" "${plist}" 2>/dev/null)
    subtype=$(/usr/libexec/PlistBuddy -c "Print :AudioComponents:0:subtype" "${plist}" 2>/dev/null)
    manufacturer=$(/usr/libexec/PlistBuddy -c "Print :AudioComponents:0:manufacturer" "${plist}" 2>/dev/null)

    if [[ -z "${type}" || -z "${subtype}" || -z "${manufacturer}" ]]; then
        echo "FAIL auval (${name}): no AudioComponents entry in ${plist}"
        ran=$((ran + 1))
        status=1
        return 0
    fi

    local components="${HOME}/Library/Audio/Plug-Ins/Components"
    local installed="${components}/${name}"
    mkdir -p "${components}"
    rm -rf "${installed}"
    cp -R "${built}" "${installed}"

    # The registrar caches what it has seen; restarting it makes the new copy visible now rather
    # than at some later rescan. It is relaunched on demand, so killing it is harmless.
    killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true

    echo "--- auval -strict -v ${type} ${subtype} ${manufacturer}"
    auval -strict -v "${type}" "${subtype}" "${manufacturer}"
    local rc=$?
    ran=$((ran + 1))
    [[ ${rc} -eq 0 ]] || { echo "FAIL auval: ${name} (exit ${rc})"; status=1; }

    run_pluginval "${installed}"
    return 0
}

while IFS= read -r p; do run_pluginval "$p"; done < <(find "${ARTEFACTS}" -maxdepth 3 -name "*.vst3" -print)
while IFS= read -r p; do run_audio_unit "$p"; done < <(find "${ARTEFACTS}" -maxdepth 3 -name "*.component" -print)
while IFS= read -r p; do run_clap_validator "$p"; done < <(find "${ARTEFACTS}" -maxdepth 3 -name "*.clap" -print)

if [[ ${ran} -eq 0 ]]; then
    echo "validate.sh: no validator ran. This is not a pass." >&2
    exit 2
fi

[[ ${status} -eq 0 ]] && echo "validate.sh: ${ran} validator run(s) passed."
exit ${status}
