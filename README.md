Requires setup [1B](https://github.com/ColoradoEmbeddedAI/setup/blob/main/parts/1B-arm-toolchain-and-renode.md) ([1D](https://github.com/ColoradoEmbeddedAI/setup/blob/main/parts/1D-stm32f4-discovery-board.md) if using the board) ([setup v2](https://github.com/ColoradoEmbeddedAI/setup))

# STM32F4DISCOVERY Blink Demo

Bare-metal application for the STM32F407VG on the STM32F4DISCOVERY board.
Three progressive features, each enabled by a compile-time flag.

| Part | Flag | Description |
|------|------|-------------|
| 1 | _(none)_ | Green LED (PD12) blinks at 0.5 Hz (1 s ON / 1 s OFF) |
| 2 | `ENABLE_UART_TX` | Prints a message over USART2 on each toggle |
| 3 | `ENABLE_UART_RX` | Accepts `rate <ms>` commands via USART2 to change speed |

No RTOS, no HAL — direct register access only.

`main.cpp` is C++ written in a C style (C++17, no exceptions or RTTI), the
same language as the ExecuTorch projects that follow, so you can carry this
code into them unchanged. Startup is assembly and `syscalls.c` is C. One
C++ detail matters on bare metal: interrupt handlers such as
`SysTick_Handler` are declared `extern "C"`, because C++ changes ("mangles")
function names and the vector table in the startup code looks for the plain
C name. The comment above `SysTick_Handler` in `main.cpp` explains it.

---

## Prerequisites

Setup part [1B (ARM toolchain and Renode)](https://github.com/ColoradoEmbeddedAI/setup/blob/main/parts/1B-arm-toolchain-and-renode.md) installs the ARM GCC toolchain,
CMake and Ninja. That is enough to build. To flash, debug and watch the UART
on the board, also do setup part [1D (STM32F4 Discovery board)](https://github.com/ColoradoEmbeddedAI/setup/blob/main/parts/1D-stm32f4-discovery-board.md).

If you don't have the board, build the `uart-rxtx` variant here and run it
in Renode with `first_renode`.

`gdb-multiarch` is not packaged for macOS. The ARM toolchain ships its own
`arm-none-eabi-gdb`, which does the same job. Wherever this README says
`gdb-multiarch`, use `arm-none-eabi-gdb` instead.

---

## Hardware Connections

```
STM32F4DISCOVERY    USB-UART adapter
─────────────────   ────────────────
PA2  (USART2 TX) ── RX
PA3  (USART2 RX) ── TX
GND              ── GND
```

The Discovery board does **not** have an onboard USB-UART bridge (unlike Nucleo
boards). Connect a 3.3 V-compatible USB-UART adapter to the P2 header.

LED PD12 (green) is on-board — no external wiring needed.

---

## Build

All commands run from the `first_embedded/` directory.

### Part 1 — LED blink only

```bash
cmake --preset stm32-blink
cmake --build --preset blink
# output: build/blink/firmware.elf  build/blink/firmware.bin
```

### Part 2 — Blink + UART TX

```bash
cmake --preset stm32-uart-tx
cmake --build --preset uart-tx
# output: build/uart-tx/firmware.elf  build/uart-tx/firmware.bin
```

### Part 3 — Blink + UART bidirectional

```bash
cmake --preset stm32-uart-rxtx
cmake --build --preset full
# output: build/uart-rxtx/firmware.elf  build/uart-rxtx/firmware.bin
```

---

## Clean

**Incremental clean** — removes compiled objects but keeps the CMake cache
(no need to re-run `cmake --preset` before the next build):

```bash
cmake --build build/blink     --target clean
cmake --build build/uart-tx   --target clean
cmake --build build/uart-rxtx --target clean
```

**Full clean** — deletes the entire build directory including the CMake cache.
Required after changing toolchain settings or CMake options; you must
re-run `cmake --preset <name>` before building again:

```bash
rm -rf build/          # all presets at once
# or selectively:
rm -rf build/blink
```

---

## Flash (no debugger)

Flash the firmware and immediately start the chip running:

```bash
# Examples below use the Part 1 (blink-only) build.
# Replace build/blink with build/uart-tx or build/uart-rxtx for Parts 2 and 3.

# Using the CMake helper target:
cmake --build build/blink --target flash

# Or directly with OpenOCD:
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
  -c "transport select hla_swd" \
  -c "program build/blink/firmware.bin 0x08000000 verify reset exit"
```

The `verify` step reads back flash to confirm a correct write; `reset exit`
resets the chip and closes OpenOCD so the chip runs freely.

> **No port to configure.** OpenOCD talks to the on-board ST-LINK probe as a raw
> USB device (via libusb), not through a serial/`tty` port. `interface/stlink.cfg`
> supplies the ST-LINK USB VID/PID list and OpenOCD claims the first matching
> probe automatically — nothing to pass on the command line. This is a separate
> connection from the USB-UART adapter picocom uses (`/dev/ttyUSB0` on Linux/WSL,
> `/dev/cu.usbserial-*` on macOS). If
> you have more than one ST-LINK attached, disambiguate with `-c "adapter serial
> <hex-serial>"`.

---

## GDB Debug Session

Two terminals are required.

**Terminal 1 — start the OpenOCD GDB server** (chip halts, waits for debugger):

```bash
# Using the CMake helper target:
cmake --build build/blink --target debug

# Or directly:
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
  -c "transport select hla_swd"
# OpenOCD listens on :3333 (GDB) and :4444 (telnet).
# Leave this terminal running.
```

**Terminal 2 — connect GDB**:

```bash
# Example uses the Part 1 (blink-only) build.
# Replace build/blink/firmware.elf with build/uart-tx/firmware.elf
# or build/uart-rxtx/firmware.elf for Parts 2 and 3.
gdb-multiarch build/blink/firmware.elf
# macOS: arm-none-eabi-gdb build/blink/firmware.elf
```

### Essential GDB commands

```gdb
# Connect to the running OpenOCD server
(gdb) target remote :3333

# Reset the chip and halt at the very first instruction (Reset_Handler)
(gdb) monitor reset halt

# Flash firmware from within GDB (alternative to the openocd program command)
(gdb) load

# Set a breakpoint and run to it
(gdb) break main
(gdb) continue

# Step through code
(gdb) step          # step into calls
(gdb) next          # step over calls

# Inspect global variables
(gdb) print g_ticks
(gdb) print g_half_period_ms

# Change a variable at runtime without reflashing
(gdb) set var g_half_period_ms = 100   # 5 Hz blink

# Read CPU registers
(gdb) info registers
(gdb) print/x $pc

# Examine memory (4 words at the stack pointer)
(gdb) x/4xw $sp

# Call stack
(gdb) backtrace

# Run freely — no breakpoint, chip runs just like after a normal flash.
# GDB prompt does not return; the LED will start blinking.
(gdb) continue

# While the chip is running, press Ctrl-C in the GDB terminal to halt it.
# GDB will print the current PC and you can inspect state normally:
#   Program received signal SIGINT, Interrupt.
#   0x08000... in SysTick_Handler () ...
#   (gdb) print g_ticks

# Reset and run freely without halting (useful to simulate a power-cycle)
(gdb) monitor reset run

# Disconnect from OpenOCD without resetting the chip
(gdb) detach

# Exit GDB entirely (also works: Ctrl-D)
(gdb) quit
```

After exiting GDB, OpenOCD keeps running and the chip continues executing.
Press **Ctrl-C** in Terminal 1 to shut down the OpenOCD session when you are done.

### Disassembly

```bash
cmake --build build/blink --target disasm
```

---

## picocom (Parts 2 and 3)

picocom is installed by setup part 1D (STM32F4 Discovery board).

Connect at 115200 baud, 8N1, no flow control:

```bash
picocom -b 115200 /dev/ttyUSB0
# adjust the device node to your adapter:
#   Ubuntu / WSL: /dev/ttyUSB0  (or /dev/ttyACM0)
#   macOS:        /dev/cu.usbserial-XXXX  (use cu.*, not tty.*)
```

To find the port, run `python3 -m serial.tools.list_ports -v` (pyserial, from
setup part 1D; activate the venv you installed it into first) and look for the
USB-UART adapter (e.g. CP2102). On macOS, `ls /dev/cu.*` works too.

The firmware already sends `\r\n` line endings, so no `--imap` option is
needed. The blank line between messages in the output below is part of the
firmware's output.

To exit picocom at any time: **Ctrl-A** then **Ctrl-X**.

### Part 2 — observing UART output

After flashing the `uart-tx` build and connecting picocom, you will see a
startup banner followed by a blink message every second:

```
=== STM32F4DISCOVERY blink demo ===

blink: LED ON   period=2000 ms

blink: LED OFF  period=2000 ms

blink: LED ON   period=2000 ms
...
```

No input is needed — just watch the output scroll.

### Part 3 — rate control

After flashing the `uart-rxtx` build you will see the same banner plus a
usage hint and a `> ` prompt. Type commands followed by **Enter**:

| Command | Effect |
|---------|--------|
| `rate 2000` | 0.5 Hz (default, 1 s ON / 1 s OFF) |
| `rate 1000` | 1 Hz |
| `rate 500`  | 2 Hz |
| `rate 200`  | 5 Hz (fastest allowed) |

The board echoes each character as you type and reprints `> ` after each
blink message so the prompt is never lost. Backspace works.

> **Note:** blink messages will continue to appear in the middle of your
> typing — for example you might see `blink: LED OFF  period=2000 ms`
> interrupt `rate 20` as you type. This is normal. The board is buffering
> your keystrokes independently of what it prints, so when you finish
> typing and press **Enter** the full command is processed correctly.

---

## Fault Diagnosis

If the board freezes in `Default_Handler`, attach GDB and inspect:

```gdb
(gdb) monitor reset halt
(gdb) info registers r1 r2 r3
```

| Register | Meaning |
|----------|---------|
| `r1` | PC at the time of fault |
| `r2` | LR at the time of fault |
| `r3` | CFSR (Configurable Fault Status Register) |

**Common CFSR values:**

| CFSR | Cause |
|------|-------|
| `0x00000001` | IACCVIOL — instruction access violation |
| `0x00020000` | UNALIGNED — unaligned memory access |
| `0x00080000` | NOCP — FPU not enabled (should not happen; startup enables it) |
| `0x00010000` | UNDEFINSTR — undefined instruction |

Decode the faulting address:

```bash
arm-none-eabi-addr2line -e build/blink/firmware.elf 0x<r1_value>
```
