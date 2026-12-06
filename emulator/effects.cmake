# FunBox emulator: the effects, with the settings of their Makefiles.
# MAIN/SOURCES are relative to software/, INCLUDES relative to the repo root.
# An effect whose MAIN file does not exist is skipped.

# The user's effects
fb_add_effect(Granite  MAIN Granite/granite.cpp   CXX_STD 20)
fb_add_effect(Multi    MAIN Multi/multi.cpp       CXX_STD 20)
fb_add_effect(Devinera MAIN Devinera/devinera.cpp CXX_STD 20 LGPL)
fb_add_effect(Syrius    MAIN Syrius/syrius.cpp     CXX_STD 20)
fb_add_effect(Bluestone MAIN Bluestone/bluestone.cpp CXX_STD 20)

# GuitarML effects
fb_add_effect(Balnea  MAIN Balnea/balnea.cpp   SOURCES Balnea/tape_modulator.cpp CXX_STD 20 LGPL)
fb_add_effect(Cassini MAIN Cassini/cassini.cpp LGPL)
fb_add_effect(Pluto   MAIN Pluto/pluto.cpp     SOURCES Pluto/reverbsc96.cpp LGPL)
fb_add_effect(Saturn  MAIN Saturn/saturn.cpp)
fb_add_effect(Venus   MAIN Venus/venus.cpp     LGPL)
fb_add_effect(Uranus  MAIN Uranus/uranus.cpp
              SOURCES Uranus/granularplayermod.cpp Uranus/operator.cpp
              INCLUDES infra/include q/q_lib/include
              CXX_STD 20 LGPL)

# Experiments
fb_add_effect(ChorusVerb     MAIN Experiments/ChorusVerb/chorusverb.cpp LGPL)
fb_add_effect(DenoiseFFT     MAIN Experiments/DenoiseFFT/denoise.cpp)
fb_add_effect(FmSynth        MAIN Experiments/FmSynth/fmsynth.cpp
              SOURCES Experiments/FmSynth/operator.cpp LGPL)
fb_add_effect(Granular       MAIN Experiments/Granular/granular.cpp LGPL)
fb_add_effect(NoiseFilterFFT MAIN Experiments/NoiseFilterFFT/noisefilter.cpp)
fb_add_effect(SamplerTest    MAIN Experiments/SamplerTest/sampler.cpp LGPL)
fb_add_effect(SimpleDelay    MAIN Experiments/SimpleDelay/simpledelay.cpp)
fb_add_effect(SpectralReverb MAIN Experiments/SpectralReverb/spectralreverb.cpp)
