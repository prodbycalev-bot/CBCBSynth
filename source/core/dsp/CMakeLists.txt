# relic_dsp — the shared DSP library: oscillators, filters, envelopes, nonlinearities,
# oversampling and the component-variance model.
#
# Links juce_dsp for FFT and oversampling primitives (ADR-003 permits juce_dsp and
# juce_audio_basics in core; JUCE GUI modules are neither linked nor includable).

relic_add_module(relic_dsp
    SOURCES
        AgeModel.cpp
        AnalogDrift.cpp
        DriftSource.cpp
        Envelope.cpp
        Oversampler.cpp
    HEADERS
        AgeModel.h
        AnalogDrift.h
        DelayLine.h
        DiodeLadderFilter.h
        DiodeLadderFilterLanes.h
        DriftSource.h
        DspMath.h
        FloatLanes.h
        Envelope.h
        LadderFilter.h
        LadderFilterLanes.h
        Oscillator.h
        OtaCascadeFilter.h
        OtaCascadeFilterLanes.h
        Oversampler.h
        SallenKeyFilter.h
        Saturator.h
        StateVariableFilter.h
    DEPS
        relic_util
        juce::juce_dsp
        xsimd
    NO_GUI)
