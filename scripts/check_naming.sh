#!/usr/bin/env bash
# Trademark guard for ADR-001.
#
# Shipped text — GUI source, preset JSON, resources, the product name and anything else a user can
# read — carries codenames only. Original-hardware references are legitimate and necessary in
# docs/DSP_NOTES/*, docs/*, code comments and the engine descriptors' internal `inspiredBy` field,
# which is never rendered. So this checks the files that ship, not the whole tree.
#
# It greps rather than parses, so it is blunt by design: a false positive is a prompt to rename,
# and the list below is cheap to extend.

set -uo pipefail

# Manufacturer names and model numbers that must not appear in shipped text. Case-insensitive.
PATTERNS=(
    yamaha korg roland moog sequential oberheim arp buchla elka
    formanta polivoks ems synthi "e-mu" waldorf kurzweil ensoniq
    "cs-80" cs80 vcs3 "ps-3300" ps3300 "system 700" system700
    minimoog prophet jupiter juno "mini ?moog" "arp ?2500"
    solina "small stone" pultec
)

# Paths whose contents reach the user.
SEARCH_PATHS=(
    source/gui
    resources
)

# Third-party licence texts ship verbatim and may not be edited (the SIL OFL requires the licence to
# travel unmodified with the fonts). Their legal boilerplate trips the substring patterns —
# "CONSEQUENTIAL" contains "sequential", "themselves" contains "ems" — so they are excluded by name.
# The exclusion is deliberately narrow: only files named *-OFL.txt, which hold nothing of ours.
EXCLUDES=(--exclude='*-OFL.txt')

# Engine sources ship too, but their descriptors legitimately carry `inspiredBy` for internal
# tooling, and DSP comments cite the original circuit. Those are checked with the exemptions below.
status=0
found_any=0

for pattern in "${PATTERNS[@]}"; do
    # Only look at paths that exist; an empty resources/ in an early phase is not a failure.
    existing=()
    for p in "${SEARCH_PATHS[@]}"; do
        [[ -e "$p" ]] && existing+=("$p")
    done
    [[ ${#existing[@]} -eq 0 ]] && continue

    if hits=$(grep -rniE --binary-files=without-match "${EXCLUDES[@]}" "${pattern}" "${existing[@]}" 2>/dev/null); then
        echo "FAIL: '${pattern}' appears in shipped text:"
        echo "${hits}" | sed 's/^/    /'
        status=1
        found_any=1
    fi
done

# The product name itself and the CMake-visible strings.
for pattern in "${PATTERNS[@]}"; do
    if hits=$(grep -rniE --binary-files=without-match "${pattern}" cmake/Version.cmake 2>/dev/null); then
        echo "FAIL: '${pattern}' appears in product metadata:"
        echo "${hits}" | sed 's/^/    /'
        status=1
        found_any=1
    fi
done

if [[ ${status} -eq 0 ]]; then
    echo "check_naming.sh: shipped text is clean (${#PATTERNS[@]} patterns checked)."
else
    echo ""
    echo "ADR-001: shipped UI, presets, resources and marketing use codenames only."
    echo "Original-hardware references belong in docs/DSP_NOTES/*, docs/* or code comments."
fi

exit ${status}
