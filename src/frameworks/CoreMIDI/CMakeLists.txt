project(CoreMIDI)

remove_sdk_framework(CoreMIDI)

set(DYLIB_COMPAT_VERSION "1.0.0")
set(DYLIB_CURRENT_VERSION "69.0.0")

set(FRAMEWORK_VERSION "A")

generate_sdk_framework(CoreMIDI
    VERSION ${FRAMEWORK_VERSION}
    HEADER "include/CoreMIDI"
)

set_property(SOURCE src/MIDI1.cpp APPEND PROPERTY COMPILE_OPTIONS -std=c++17 -fblocks)

add_framework(CoreMIDI
    FAT
    CURRENT_VERSION
    VERSION ${FRAMEWORK_VERSION}

    SOURCES
        src/CoreMIDI.m
        src/MIDI1.cpp
        src/MIDICIProfile.m
        src/MIDICIProfileState.m
        src/MIDICISession.m
        src/BLEMIDIAccessor.m
        src/MIDINetworkSession.m
        src/MIDINetworkHost.m
        src/MIDINetworkConnection.m
        src/MIDIServices.m

    DEPENDENCIES
        system
        objc
        cxx
        CoreFoundation
        Foundation
)
