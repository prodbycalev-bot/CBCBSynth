# The plugin target: the only place that knows about JUCE's plugin wrappers and parameter classes.

set(relic_formats VST3)

if(APPLE)
    list(APPEND relic_formats AU)
endif()

if(RELIC_BUILD_STANDALONE)
    list(APPEND relic_formats Standalone)
endif()

# AAX is structurally ready but not built: it needs Avid's SDK, which cannot be committed here and
# requires a developer account. To enable, fetch the SDK, point juce_set_aax_sdk_path at it and add
# AAX to relic_formats. Doing it this way keeps the brief's "AAX-ready, don't ship it" requirement
# honest — there is no half-configured AAX target pretending to work.
# TODO(phase-10): wire up AAX behind RELIC_BUILD_AAX once an SDK path is available (RELIC-005).

juce_add_plugin(Relic
    PRODUCT_NAME                "Relic"
    COMPANY_NAME                "${RELIC_COMPANY_NAME}"
    COMPANY_WEBSITE             "https://${RELIC_COMPANY_DOMAIN}"
    BUNDLE_ID                   "${RELIC_BUNDLE_ID_PREFIX}.relic"
    PLUGIN_MANUFACTURER_CODE    "${RELIC_PLUGIN_MANUFACTURER_CODE}"
    PLUGIN_CODE                 "${RELIC_PLUGIN_CODE}"
    FORMATS                     ${relic_formats}
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE   # type-in value editing needs it
    COPY_PLUGIN_AFTER_BUILD     FALSE  # never install into the user's plugin folders from a build
    VST3_CATEGORIES             "Instrument" "Synth"
    AU_MAIN_TYPE                "kAudioUnitType_MusicDevice"
    AU_SANDBOX_SAFE             TRUE
    VST3_AUTO_MANIFEST          FALSE  # the moduleinfo step needs to load the binary; not on CI
)

target_sources(Relic
    PRIVATE
        HostParameter.cpp
        RelicEditor.cpp
        RelicProcessor.cpp
        presets/FactoryPresets.cpp
        # Header-only, listed for IDEs.
        HostEffectSlotAccess.h
        HostEngineAccess.h
        HostModulationAccess.h
        HostParameterAccess.h
        HostPresetAccess.h
        HeldNotes.h
        OutputTap.h
        presets/FactoryPresets.h)

target_include_directories(Relic PRIVATE "${RELIC_SOURCE_ROOT}")

target_compile_definitions(Relic
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_REPORT_APP_USAGE=0)
# JUCE_STANDALONE_APPLICATION is deliberately not set here: JUCE defines it per format target, and
# defining it on the shared target redefines it for every translation unit.

# JUCE_DISPLAY_SPLASH_SCREEN is deliberately NOT defined. This JUCE version has no splash screen
# and warns if the flag is defined at all, whatever its value (juce_gui_basics.cpp). Licence choice
# is a release-time decision, not a build flag — see docs/DECISIONS.md ADR-017.

target_link_libraries(Relic
    PRIVATE
        relic_params
        relic_presets
        relic_util
        relic_voice
        relic_dsp
        # The editor's interface. Only RelicEditor.cpp includes it; the processor does not (ADR-018).
        relic_gui_kit
        # The embedded factory preset bank (resources/presets/factory).
        relic_factory_bank
        juce::juce_audio_processors
        # Headless parameter support, split out of juce_audio_processors in JUCE 8.0.11.
        # clap-juce-extensions includes its headers directly, so it must be linked here.
        juce::juce_audio_processors_headless
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

# The shared-code target hosts JUCE's module translation units; see relic_set_warnings.
relic_set_warnings(Relic JUCE_SOURCES)

# Every engine, the generated registerAllEngines() and addHostParameters() (ADR-025).
relic_link_engines(Relic)
# Every engine's editor view and the generated registerAllEngineViews() (ADR-034).
relic_link_engine_views(Relic)

# ------------------------------------------------------------------------------------------------
# CLAP
# ------------------------------------------------------------------------------------------------
if(RELIC_BUILD_CLAP)
    clap_juce_extensions_plugin(TARGET Relic
        CLAP_ID "${RELIC_CLAP_ID}"
        CLAP_FEATURES instrument synthesizer stereo
        CLAP_MANUAL_URL "https://${RELIC_COMPANY_DOMAIN}/relic/manual"
        CLAP_SUPPORT_URL "https://${RELIC_COMPANY_DOMAIN}/support")
endif()
