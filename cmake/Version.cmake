# Single source of truth for the product version.
#
# Bump MAJOR for breaking preset/state changes, MINOR for features, PATCH for fixes.
# RELIC_STATE_SCHEMA_VERSION is independent: it is the version of the serialized state format and
# only ever increases when a migration is added (see source/core/params/Migrations.cpp).

set(RELIC_VERSION_MAJOR 0)
set(RELIC_VERSION_MINOR 1)
set(RELIC_VERSION_PATCH 0)
set(RELIC_VERSION "${RELIC_VERSION_MAJOR}.${RELIC_VERSION_MINOR}.${RELIC_VERSION_PATCH}")

# Current state/preset schema version. Never decrease. Adding a migration means bumping this.
set(RELIC_STATE_SCHEMA_VERSION 1)

# Plugin identity. These must never change once released: hosts key saved projects off them.
set(RELIC_COMPANY_NAME "Relic Audio")
set(RELIC_COMPANY_DOMAIN "relicaudio.example")
set(RELIC_BUNDLE_ID_PREFIX "com.relicaudio")
set(RELIC_PLUGIN_MANUFACTURER_CODE "Rlca") # 4 chars, one uppercase required by AU
set(RELIC_PLUGIN_CODE "Rlc1")              # 4 chars, unique per plugin
set(RELIC_CLAP_ID "com.relicaudio.relic")
