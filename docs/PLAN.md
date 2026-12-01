# Plan

## Goals

Build both FPGAs (iCE40 UP5K) for the final project:

- **Input FPGA:** debounce 18 inputs and send changes to the MCU over SPI (FPGA = master).
- **Output FPGA:** SPI slave to the MCU, 64-image SPRAM store, SPI master to the 128×128
  SH1107 OLED, and 3 LEDs.

Design is in `docs/ARCHITECTURE.md`.

## Current focus

(2026-12-01) Input FPGA code is written and its testbenches are written but **not yet run**
(user runs them in Radiant). Now walking the user through the Output FPGA display path:
`outputFpgaPkg` + `imageRam`, then `sh1107Ctrl` + `sh1107Model` + tb, reusing
`FPGA Shared/spiMaster`.

**The user writes the code themselves: don't hand tasks to the implementer until the user
says so.** The planner may write testbenches when asked. Pin assignments: wait for the user.

## Tasks

### Input FPGA

| # | Task | Depends on | Status | Notes |
|---|---|---|---|---|
| I1 | Synchronizer, debouncers, `spiFlagger`, `inputFPGA_top` | — | done | bugs fixed 2026-11-17 |
| I2 | `spiMaster` + `tb_spiMaster`, `tb_spiLink` | I1 | code done, tb not run | user runs in Radiant |
| I3 | Pin constraints, synth, check 48 MHz timing | I2 | planned | needs pin list |
| I4 | MCU SPI slave driver (3 × 6-bit frames) | I2 | deferred | with task 7 |

### Output FPGA

| # | Task | Depends on | Status | Tester? | Notes |
|---|---|---|---|---|---|
| 1 | `outputFpgaPkg` + `spiSlaveRx` + tb | — | planned | yes | CDC / oversampling |
| 2 | `cmdDecoder` + `mcuSpiBfm` + tb | 1 | planned | yes | all 4 codes, CS framing, abort |
| 3 | `imageRam` (4× SP256K, arbiter) + tb | pkg geometry | **next** | yes | can run parallel to 2 |
| 4 | ~~`spi_master_tx`~~ | — | dropped | — | replaced by `FPGA Shared/spiMaster` |
| 5 | `sh1107Ctrl` + `sh1107Model` + tb | 3, pkg | **next** | yes | `displayByte()` in pkg; latch DC on `spiLoad` |
| 6 | `outputFPGA_top` + pins + `tb_outputTop`; synth, check utilization and 24 MHz timing | 2, 5 | planned | yes | end-to-end |
| 7 | MCU `fpgaLink` driver | 1 (constants) | deferred | no | decide after FPGA side is done |
| 8 | Hardware bring-up: J1 jumper, init sequence, fix orientation/bit order | 6, 7 | planned | — | on the bench |
| 9 | (optional) `tools/img2bits.py` | — | planned | no | PNG → column-major image bytes |

Walkthrough order for the display path: package (geometry, commands, timings,
`displayByte`) and `imageRam` → `sh1107Ctrl` with its testbench → bring-up top with
`imageSelected` hard-wired until `cmdDecoder` exists.

## Decision log

| Date | Decision | Why |
|---|---|---|
| 2026-11-16 | One message per CS-low transaction; extra bits ignored | Resyncs on every message; lets the MCU send whole bytes (LED msg padded to 8 bits) |
| 2026-11-16 | MSB first, SPI mode 0 | Standard; matches MCU byte order |
| 2026-11-16 | Images in the 4 SPRAM blocks | 64 × 16 Kbit = exactly 1 Mbit of SPRAM; image index bits pick the block |
| 2026-11-16 | Single 24 MHz clock domain on the Output FPGA, MCU SPI oversampled (SCK ≤ 3 MHz) | Avoids a second clock domain; bandwidth is far more than needed |
| 2026-11-16 | Display SCLK 3 MHz (sysclk/8) | SH1107 limit is 4 MHz at 3.3 V |
| 2026-11-16 | Image select takes effect at the next frame boundary | No mixed frames |
| 2026-11-16 | RAM write port has priority over display reads | Writes can't stall the SPI slave; display reads have lots of slack |
| 2026-11-16 | Toolchain: Lattice Radiant + Questa | User choice |
| 2026-11-16 | Display stays blank (init + clear) until the first `10` select message | SPRAM powers up with garbage |
| 2026-11-16 | LEDs external on GPIO, active low (1 bit in message → pin driven low) | User choice; reset = all off (pins high) |
| 2026-11-16 | MCU driver (task 7) deferred until the FPGA side is done | User choice |
| 2026-11-16 | Image format **column-major**, word address `{image, x, y[6:4]}` | SH1107 bytes are 8 vertical pixels; one RAM read per display byte. Whoever makes the images must output columns |
| 2026-11-16 | Board: UPduino v3.1, iCE40UP5K-SG48 | User's hardware |
| 2026-11-17 | Input FPGA is SPI master to the MCU; fabric SPI, not the SB_SPI hard IP | Simpler; hard IP needs a register-programming bus FSM |
| 2026-11-17 | Input link: 18 bits per CS-low, mode 0, MSB first, 1 MHz; MCU reads 3 × 6-bit frames | STM32L432 SPI supports 4–16-bit frames; no padding |
| 2026-11-17 | `spiFlagger` clears its flag on `spiLoad` (data captured), not on transfer done | A change during a transfer would otherwise be lost |
| 2026-11-17 | CS falls one half SCK period before the first rising edge | Conventional; meets STM32 and SH1107 setup |
| 2026-12-01 | Reuse `spiMaster` for the display (8-bit, SCLKCOUNTER 3); `spi_master_tx` dropped | One SPI master for both FPGAs; DC latched by `sh1107Ctrl` on `spiLoad` |
| 2026-12-01 | Shared code in `FPGA Shared/` (`counter`, `spiMaster`, `sim/tbCheckPkg`, `sim/spiSlaveModel`) | One copy used by both FPGA projects |
| 2026-12-01 | Output FPGA follows the Input FPGA code style: camelCase, async active-low `reset` | Needed to reuse `spiMaster`; matches the user's existing code |

## Open questions

- Pin assignments for both boards (user will provide). (Needed by I3 and task 6.)
- Radiant project files are not in the repo; moving files into `FPGA Shared/` means the
  Input FPGA Radiant project must re-add `counter.sv`, `spiMaster.sv` and the sim helpers
  from their new paths.

## Known issues / risks

- Input FPGA testbenches compile but have not been run yet (no command-line `vsim` license).
- SH1107 command bytes confirmed from the SH1107 V2.1 datasheet. Mirroring and the `D3`
  offset still need a hardware check (task 8).
- Init sequence values (DC-DC `AD 8A`, offset `D3 60`) come from the bare module datasheet;
  the Adafruit board may need different ones.
- `SP256K` port names come from memory; confirm in Radiant's library reference.
- Protocol constants are duplicated in SV and C (unavoidable across languages).

## Consolidation candidates

- `twoFlopSynchronizer` → `FPGA Shared/` once the Output FPGA's `spiSlaveRx` needs it.
