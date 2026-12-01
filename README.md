# ECEN 361 Guitar Pedal

## Overview

The goal of this project is to design and implement a portable, standalone
guitar loop pedal using an STM32 microcontroller. The device will accept an
analog audio signal from an electric guitar, record and store the signal on
an SD card, and play the recorded audio through an amplifier. The guitarist
will control recording, playback, and loop management using a footswitch,
while LED indicators provide visual feedback about the current operating
state.

## Required tools

For targeting an L476RG (STM32L476RGTx).

| Tool | Version | Do you need it? |
|---|---|---|
| [STM32CubeIDE](https://www.st.com/en/development-tools/stm32cubeide.html) | 2.1.1 or newer | If you're using CubeIDE. Bundles GCC 14.3.1, CMake, and Ninja. |
| [STM32CubeCLT](https://www.st.com/en/development-tools/stm32cubeclt.html) | Latest | If you want to build on the command line. Bundles the same GCC, CMake, Ninja, and ST-LINK tools. |
| [STM32CubeMX](https://www.st.com/en/development-tools/stm32cubemx.html) (standalone) | 6.18.x | If you want to edit the `.ioc`. Since CubeIDE 2.0, CubeMX is a separate install. |
| [OpenOCD](https://openocd.org/) | Any recent | If you want to run `scripts/flash.sh`. |

Older CubeIDE versions cannot import CubeMX-generated CMake projects.

On Windows, clone the repository closer to the C (or any) drive root (for
example, `C:\src\`) and avoid paths with spaces. Deep HAL paths can exceed
the Windows 260-character path limit.

## Importing into CubeIDE

Because this is a CMake project, project flows will deviate in some small
but manageable ways. To bring this project into CubeIDE, walk through the
following flow:

Import with File -> STM32 Project Create/Import -> STM32 CMake Project ->
"Project with existing CMake sources"

Select `GCC` as your compiler and `STM32L476RGTx` as the MCU.

### Build configurations (presets)

CMake projects do not use CubeIDE's usual Debug/Release build
configurations. The build type comes from the presets in
`CMakePresets.json`:

| Preset | Flags | Use it for |
|---|---|---|
| `Debug` | `-O0 -g3` | General work and debugging. This is the default and should almost always be used |
| `Release` | `-Os -g0` | Checking code size and speed; breakpoints do not work. |

To change the preset, open Project -> Properties -> C/C++ Build -> CMake
Settings and select it from the list. Each preset builds into its own
folder, `build/Debug/` or `build/Release/`. After you change the preset,
run Project -> Clean before you build.

### Building, flashing, and debugging

- Build: Project -> Build Project. CubeIDE takes care of it for you.
- Flash and debug: Run -> Debug As -> STM32 C/C++ Application. Point the
  debug configuration at `build/Debug/guitar-looper.elf`.
- Do not commit `.launch` files. They hold machine-specific paths.

### After editing the `.ioc`

1. In standalone CubeMX, click Generate Code.
2. In CubeIDE, press F5 (File -> Refresh) to pick up the new files.

### If headers show red squiggles

The project builds, but the editor cannot resolve headers or macros. Fix:

1. Open Project -> Properties -> C/C++ General -> Preprocessor Include
   Paths, Macros etc. -> Providers.
2. Enable "CDT GCC Build Output Parser".
3. Select Compilation Database Parser. On its Build Parser tab, select
   "CDT GCC Build Output Parser".
4. Click Apply and Close, then rebuild the index (Project -> C/C++ Index ->
   Rebuild).

## Command-line workflow

With STM32CubeCLT or another `arm-none-eabi-gcc` on your `PATH`:

```sh
cmake --preset Debug          # configure
cmake --build --preset Debug  # build
scripts/flash.sh              # build and flash over ST-LINK (needs OpenOCD)
scripts/flash.sh Release      # same, with the Release preset
```

The repository includes a `.clangd` for editors that use clangd. Start
clangd with `--query-driver=**/arm-none-eabi-g*` so that clangd can find
the toolchain's system headers.

## CMake things to know

1. `.c` files created in `Core/Src/` will not automatically be added as
build targets. You *must* add the relative path to the file in the
`target_sources` block of the top-level `CMakeLists.txt` in order for your
build to pick them up. New include folders go in `target_include_directories`.
CubeIDE's Paths and Symbols settings have no effect on the build.
2. Previous flows for editing the `.ioc` should be the same; `.ioc`
changes should be gradual and there shouldn't be a lot of conflict here.
3. Never change the `.ioc`'s toolchain from CMake to CubeIDE or anything
else

## Software architecture

<!-- A second copy of this graph exists in Docs/arch.mmd for redundancy
purposes -->
```mermaid
flowchart TB
    subgraph LEGEND["Execution context"]
        direction LR
        L1["Interrupt context<br/>fast, never blocks"]:::isr
        L2["Main loop<br/>may block"]:::main
        L3["Called from both"]:::shared
    end

    subgraph APP["Application"]
        SM["Looper state machine<br/>empty / record / play / overdub / stopped"]:::main
    end

    subgraph SVC["Services"]
        LE["Loop engine<br/>input filter, loop position,<br/>overdub mix, soft clip"]:::isr
        SS["Storage streamer<br/>record FIFO (500 ms hold) + playback FIFO<br/>in-place overdub in LOOP.RAW"]:::main
        GD["Gesture detector<br/>latching switch: debounce,<br/>tap / double tap (TIM7 1 ms ISR)"]:::isr
        EQ[("Event queue")]:::shared
        LED["Status LED<br/>blink pattern per state"]:::main
    end

    subgraph DRV["Drivers"]
        AIO["Audio I/O<br/>TIM6 TRGO → ADC + DAC, circular DMA"]:::isr
        SD["SD card<br/>SDMMC1 1-bit + DMA, FatFS"]:::main
        GPIO["GPIO<br/>footswitch PB0 in, LD2 PA5 out"]:::shared
    end

    HAL["STM32 HAL (CubeMX generated)"]:::shared

    %% Controls: ISR side produces events, main loop consumes them
    GD -. "read footswitch" .-> GPIO
    GD -. "EVT_TAP / EVT_DOUBLE<br/>+ sample index" .-> EQ
    EQ -- "pop event" --> SM
    SM -- "play, stop" --> LE
    SM -- "record / overdub intervals, clear" --> SS
    SM -- "state changed" --> LED

    %% Real-time audio path (ISR context)
    AIO -. "half/full DMA callback" .-> LE
    LE -. "block to record FIFO" .-> SS
    SS -. "block from playback FIFO" .-> LE
    LE -. "fill DAC buffer" .-> AIO

    %% Main-loop work
    SS -- "write_block / read_block" --> SD
    LED -- "set pins" --> GPIO

    AIO --> HAL
    SD --> HAL
    GPIO --> HAL

    classDef isr fill:#FAECE7,stroke:#993C1D,color:#4A1B0C,stroke-dasharray:5 5
    classDef main fill:#E1F5EE,stroke:#0F6E56,color:#04342C
    classDef shared fill:#F1EFE8,stroke:#5F5E5A,color:#2C2C2A
```
