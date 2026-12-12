# Make an AyPlug

Copy this directory into your own working folder. Configure against a local installation:

~~~sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=/absolute/path/to/installed -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
~~~

Reed.c is the instrument starting point. Trim.cpp is an effect with no Qt dependency. Both include a C-compatible parameter/state helper. To build just your own effect, copy Trim.cpp to Balance.cpp, replace its four descriptor strings with **org.example.balance**, **Balance**, **My Studio**, **1.0.0**, pick a unique state tag and change CMakeLists.txt to:

~~~cmake
cmake_minimum_required(VERSION 3.20)
project(BalancePlugin LANGUAGES CXX)
find_package(AyaoriSDK 2 REQUIRED CONFIG)
ayaori_add_plugin(Balance
  ID org.example.balance VENDOR "My Studio" VERSION 1.0.0
  ROLE effect SOURCES Balance.cpp)
~~~

For an instrument use ROLE instrument and add MIDI if it accepts note messages. Set NAME explicitly if the display name differs from the target. For a C-only module, project(... LANGUAGES C) is enough. Configure a new build folder and run:

~~~sh
cmake --build build --config Release --target Balance_bundle
~~~

The package is build/Balance.ayplug (or build/Release/Balance.ayplug). Keep the adjacent Balance.ayplug.sha256 as your independent local build record. In the installed CLI run **ayplug probe** with the absolute package directory and that pin. The host checks both name/ID/role and bytes. Use the rendered WAV example from the SDK documentation to hear your effect after Reed.

## Implementation checklist

1. Keep parameter IDs and units stable across updates. Add migration to load() before changing your state schema. Never serialize a native struct, pointer, sample rate or path.
2. Keep the table alive for the lifetime of the loaded library. Export ayaori_plugin_v2 returning a valid table only for version 2. C++ implementations must use C linkage. Never throw across a callback.
3. Allocate in create, free in destroy. Both belong to the same module. Validate the entire event list before modifying DSP state. An invalid block returns AY_INVALID; silence a valid distinct output buffer.
4. Process stereo sample pairs. Automation occurs **before** its indexed frame. A missing input is normal for instruments and an error for effects. No I/O, allocation, locking or UI inside process/reset.
5. Exercise invalid state, note-off, panic, seek/reset and arbitrary block splits. Test what happens when an asset is missing or corrupt. New code executes inside the host; only load trusted builds.

Kit and example code: GPL-3.0-only. Preserve the license and provide matching source when distributing the examples or modified copies.
