# Architecture

## Commands

Toolchain: **Lattice Radiant 2026.1** (synthesis, place & route, programming) + its bundled
**Questa** (simulation). `vlog` works from any shell; `vsim` only gets a license when started
from inside Radiant, so run simulations there.

| Purpose | Command |
|---|---|
| Compile / lint Input FPGA + its testbenches (any shell) | see below |
| Simulate | In Radiant's Questa: compile in the order below, set the top to a `tb_*` module, `run -all`. Each testbench ends with `$stop` and prints `ALL TESTS PASSED` or a failure count. |
| Synthesize + place & route | Radiant GUI (project files are not in the repo yet) |
| Program | Radiant programmer (TBD) |
| Build / flash (MCU) | TBD |

Compile order (Input FPGA):

```
C:/lscc/radiant/2026.1/questasim/win64/vlog.exe -sv -lint \
  "FPGA Shared/counter.sv" "FPGA Shared/spiMaster.sv" \
  "Input FPGA/debouncer.sv" "Input FPGA/edgeDebouncer.sv" "Input FPGA/twoFlopSynchronizer.sv" \
  "Input FPGA/spiFlagger.sv" "Input FPGA/inputFPGA_top.sv" \
  "FPGA Shared/sim/tbCheckPkg.sv" "FPGA Shared/sim/spiSlaveModel.sv" \
  "Input FPGA/sim/tb_spiMaster.sv" "Input FPGA/sim/tb_spiLink.sv"
```

Simulating a `*_top` module needs Radiant's iCE40UP library for `HSOSC` (`vsim -L iCE40UP …`).

## Overview

Final project with three pieces of hardware:

- **Input FPGA** (iCE40UP5K): reads 18 switch/button/dial/wire inputs, debounces them, and
  sends the debounced state to the MCU over SPI whenever it changes. FPGA = SPI master.
- **MCU** (STM32L432KC): SPI slave to the Input FPGA, SPI master to the Output FPGA.
- **Output FPGA** (iCE40UP5K-SG48 on a UPduino v3.1): SPI slave to the MCU; stores up to
  64 monochrome 128×128 images in SPRAM; SPI master to an Adafruit 1.12" 128×128 OLED
  (ADA5297, SH1107 controller, module ZJY-2828TSWIG01), continuously re-sending the selected
  image; drives 3 external LEDs (active low; all off at reset).

`MCU/LUTs.*` belong to another part of the project and are not described here.

HDL: SystemVerilog.

## Structure

```
FPGA Shared/                 used by both FPGAs; one copy only
  counter.sv                 free-running counter with enable and MAX (also used as a clock divider)
  spiMaster.sv               generic SPI master: mode 0, MSB first, DATAWIDTH bits per CS-low
  sim/
    tbCheckPkg.sv            check() / reportResults() pass-fail bookkeeping for testbenches
    spiSlaveModel.sv         testbench SPI slave: records words, checks bus timing
Input FPGA/
  inputFPGA_top.sv           pins, HSOSC 48 MHz, wiring
  twoFlopSynchronizer.sv     2-flop synchronizer for the 18 inputs
  debouncer.sv               10-sample AND debouncer (one direction)
  edgeDebouncer.sv           debounces both edges using two debouncers
  spiFlagger.sv              raises spiFlag when the debounced inputs change
  sim/
    tb_spiMaster.sv          spiMaster alone
    tb_spiLink.sv            spiFlagger + spiMaster together
Output FPGA/                 (not written yet; planned names)
  outputFpgaPkg.sv           constants: protocol codes, geometry, SH1107 commands, timings, pixel mapping
  outputFPGA_top.sv          pins, HSOSC 48 MHz ÷ 2, power-on reset, wiring
  spiSlaveRx.sv              MCU link: synchronizes SCK/MOSI/CS, emits one bit per SCK edge
  cmdDecoder.sv              parses messages -> LED register, image select, RAM write port
  imageRam.sv                4x SP256K + write-priority arbiter
  sh1107Ctrl.sv              display reset, init, clear, frame streaming (uses FPGA Shared/spiMaster)
  pins.pdc                   pin assignments
  sim/
    tb_<module>.sv           one testbench per module
    tb_outputTop.sv          end-to-end: MCU BFM -> FPGA -> SH1107 model
    mcuSpiBfm.sv             testbench driver that sends protocol messages
    sh1107Model.sv           testbench OLED: wraps spiSlaveModel, decodes bytes + DC into a framebuffer
MCU/
  fpgaLink.h / .c            Output FPGA messages + Input FPGA receive (deferred)
```

## FPGA Shared: `spiMaster`

- Parameters: `DATAWIDTH`, `DATAWIDTHWIDTH` (must hold `DATAWIDTH`), `SCLKCOUNTER`
  (half SCK period = `SCLKCOUNTER + 1` clk cycles), `SCLKCOUNTERWIDTH`.
- Ports: `clk`, `reset` (async, active low), `data`, `spiFlag` (request), `spiLoad` (one-clk
  pulse when `data` is captured), `sclk`, `ce` (chip select, active low), `mosi`.
- States: IDLE → SETUP → SHIFT → HOLD → GAP → IDLE. `ce` falls at the end of SETUP, exactly
  one half period before the first rising edge. `mosi` changes on falling edges. `ce` rises
  after HOLD and stays high at least a half period (GAP).
- **Handshake:** the requester raises `spiFlag` with `data` valid and drops it (or moves to
  the next item) on `spiLoad`. `spiLoad` is exactly one clk wide. Any per-word side signal
  (e.g. the display's D/C) is latched by the requester on `spiLoad`.
- Instances:

| User | DATAWIDTH | SCLKCOUNTER | Clock | SCK |
|---|---|---|---|---|
| Input FPGA → MCU | 18 | 23 | 48 MHz | 1 MHz |
| Output FPGA → SH1107 | 8 | 3 | 24 MHz | 3 MHz |

## Input FPGA

### Data flow

```
pins -> twoFlopSynchronizer -> edgeDebouncer -> spiFlagger --spiFlag/lastInput--> spiMaster --SPI--> MCU
                                    ^  sold = lastInput  |  <--------spiLoad--------'
msCount (counter, 1 ms) -----------+---------------------'
```

- Clock: `HSOSC` 48 MHz. `msCount` counts 0…47999 (1 ms).
- `edgeDebouncer` samples when `msCount == 4799`; `spiFlagger` checks when
  `msCount == 47999`, so the two never act on the same tick.
- `spiFlagger` copies the debounced inputs into `sold` (`lastInput`) and raises `spiFlag`
  when they differ; it clears the flag on `spiLoad`. A change during a transfer re-raises
  the flag, so the newest value is always sent next.

### Input FPGA → MCU link

- FPGA is master. SPI mode 0, MSB first, SCK 1 MHz, one 18-bit message per CS-low (~20 µs).
- Bit order on the wire (first → last):
  `wires[3:0], switches[3:0], buttons[3:0], dial2[2:0], dial1[2:0]`.
- MCU side (STM32L432KC, its second SPI peripheral as slave): 3 × 6-bit frames per CS-low;
  value = `(f0 << 12) | (f1 << 6) | f2`. To recover from a lost bit, reset the SPI peripheral
  on CS rising or drop any transfer that is not exactly 3 frames.

## Output FPGA

### Data flow

```
MCU --SPI--> spiSlaveRx --bits--> cmdDecoder --+--> ledState[2:0] ----------> LED pins
                                               +--> selectedImage[5:0], imageSelected --+
                                               +--> write port --> imageRam             |
                                                                      | read port       |
                                                         sh1107Ctrl <-+-----------------+
                                                              |  spiFlag/spiLoad
                                                        spiMaster (8-bit) --SPI--> OLED (+ DC, RST from sh1107Ctrl)
```

### MCU → Output FPGA protocol

- SPI mode 0 (CPOL=0, CPHA=0), **MSB first**. FPGA has no MISO output (write-only link).
- **One message per CS-low transaction.** The FPGA resets its parser when CS goes low.
  Bits after the end of a message are ignored until CS goes high. This lets every message
  be sent as whole bytes.
- The 2-bit start code is the first two bits on the wire, written left to right.

| Code | Meaning | Following bits | Total | Sent as |
|---|---|---|---|---|
| `00` | Set LEDs | 3 bits: `led[2] led[1] led[0]` (1 = on) | 5 | 1 byte: `00 abc xxx` |
| `10` | Select displayed image | 6-bit image index | 8 | 1 byte |
| `01` | Store image | 6-bit image index, then 16384 image bits | 16392 | 2049 bytes |
| `11` | Undefined | — | — | ignored until CS high |

- **Image format:** column-major. Column 0 (leftmost) first, 128 columns of 128 bits.
  Within a column the first bit is the top pixel (y = 0). 1 = pixel on.
- **Select** latches a new image index and sets `imageSelected`; the display controller
  switches at the next frame boundary (no mixed frames).
- **Store** to the image currently on screen shows up on the next frame (tearing possible
  during the upload — acceptable).
- An aborted store (CS high early) leaves a partially written image. No error is reported.

### Image memory map (`imageRam`)

64 images × 16384 bits = 1 Mbit = exactly the UP5K's four 256 Kbit SPRAM blocks
(each 16K × 16 bit). EBR is not used for images.

- One RAM word = 16 vertically stacked pixels. One image = 1024 words. One column = 8 words.
- Word address (16 bits) = `{image[5:0], x[6:0], y[6:4]}` = `{image, wordIndex}` where
  `wordIndex` counts words in arrival order. `addr[15:14]` selects the SPRAM block,
  `addr[13:0]` is the address inside it.
- Pixel `y` within a word is at bit `15 - y[3:0]` (first received bit → MSB → top pixel).
- Ports: write (`writeEnable`, `writeAddress`, `writeData`) and read (`readRequest`,
  `readAddress` → `readValid`, `readData`). A write wins any cycle it is present; otherwise
  a pending read happens and `readValid` pulses the next clk. The reader holds
  `readRequest` until `readValid`.
- SPRAM data arrives one clk after the address, so the block-select for the output mux is
  registered. Primitive (Radiant name `SP256K`; iCEcube2 `SB_SPRAM256KA`): `PWROFF_N = 1`
  (0 powers the RAM off), `STDBY = SLEEP = 0`, `MASKWE = 4'b1111`, `CS` only for the
  selected block. Confirm exact port names in Radiant's library reference.

### Display (SH1107) notes

Sources: ZJY-2828TSWIG01 module spec, SH1107 V2.1 datasheet.

- Board ships in **I2C mode**; bridge solder jumper **J1** for SPI.
- 4-wire SPI signals: SCLK, MOSI (SI), CS, DC (A0: 1 = data, 0 = command), RST. Write-only.
- SH1107 shifts SI in on each **rising** SCLK edge, MSB (D7) first, and samples A0 on the
  8th clock. A CS falling edge resets its shift register.
- Timing at VDD 2.4–3.5 V: t_SCYC ≥ 250 ns (SCLK ≤ 4 MHz), SCLK high/low ≥ 100 ns,
  A0 setup/hold ≥ 150 ns, t_CSS ≥ 120 ns, t_CSH ≥ 60 ns. With `spiMaster` at 3 MHz
  (half period 4 clk = 167 ns) all are met; D/C is latched on `spiLoad`, before CS falls.
- Reset: RST low ≥ 10 µs, then ≤ 2 µs until ready (ZJY says wait ≥ 3 µs). Plan: 1 ms each.
- Power-on (SH1107 p. 43–44): reset → init commands → clear RAM → `AF` (display on) →
  **wait 100 ms** → send display data.
- Init sequence (ZJY §4.5): `AE`, `D5 50`, `20`, `81 4F`, `AD 8A`, `A0`, `C0`, `DC 00`,
  `D3 60`, `D9 22`, `DB 35`, `A8 7F`, `A4`, `A6`, clear, `AF`. `AD 8A` = internal DC-DC off
  (external VPP). Offset `D3 60` may need changing for the Adafruit board.
- Commands used by the frame loop: `B0 | p` page (0–15), `00 | c[3:0]` column low,
  `10 | c[6:4]` column high. Page addressing mode (`20`): column auto-increments.

#### SH1107 RAM → screen mapping

- SH1107 RAM = 16 pages × 128 columns of bytes. Page `p` bit `Dk` drives segment
  `SEG(8p + k)`; column `c` drives `COM c` (SH1107 Figure 10, ADC = 0).
- On this module segments run along screen **rows** and commons along screen **columns**
  (ZJY §1.3: Segment 0 = Row 1, Common 0 = Column 1).
- So one display byte = **8 vertically stacked pixels**: byte (page p, column c) holds
  pixels x = c, y = 8p … 8p + 7, with **D0 = top** (y = 8p).
- Display byte (page p, column c) is **half of one RAM word**: word `{image, x = c, p[3:1]}`,
  upper half if `p[0] = 0`, else lower half, **bit-reversed** (word MSB = top pixel =
  display D0). This lives in one function, `displayByte(word, pageIsOdd)` in
  `outputFpgaPkg`: even page `out[k] = word[15-k]`, odd page `out[k] = word[7-k]`.
- Mirroring (`A0`/`A1`, `C0`/`C8`) and the `D3` offset still need a hardware check; a flip
  is a one-line fix in `displayByte`. (A 90° rotation can't be fixed by commands.)

### `sh1107Ctrl`

- Parameters (shortened in testbenches): `RESET_LOW_CYCLES`, `RESET_WAIT_CYCLES`,
  `DISPLAY_ON_WAIT_CYCLES`.
- Ports: `clk`, `reset`, `selectedImage[5:0]`, `imageSelected`, RAM read port,
  `oledSclk`, `oledMosi`, `oledCs`, `oledDc`, `oledRst`. Contains one `spiMaster`
  (DATAWIDTH 8, SCLKCOUNTER 3).
- Sequence: `RESET_LOW` → `RESET_WAIT` → `INIT` (init list, DC = 0) → `CLEAR` (one blank
  frame) → `DISPLAY_ON` (`AF`) → `WAIT_ON` (100 ms) → `FRAME` forever.
- Each frame starts by latching `displayImage <= selectedImage` and
  `blank <= !imageSelected`. Blank frames send `00` for every pixel byte (also used for
  CLEAR), so the screen stays dark until the first select message.
- Frame: `page` 0…15; `pageByte` 0…130. Bytes 0–2 are `B0|page`, `00`, `10` (DC = 0);
  bytes 3–130 are pixels for `column = pageByte - 3` (DC = 1).
- Per byte: GET (header byte, blank byte, or RAM read of `{displayImage, column, page[3:1]}`
  then `displayByte`) → SEND (`spiFlag` until `spiLoad`; latch `oledDc` on `spiLoad`). GET
  overlaps the previous byte's shift-out, so the RAM read costs no time.
- Speed: ~78 clk (3.25 µs) per byte incl. per-byte CS → 2096 bytes ≈ 6.8 ms/frame (~145 fps).

## Clocking and reset

- Input FPGA: `HSOSC` 48 MHz, one clock domain. Reset = board button, active low.
- Output FPGA: `HSOSC` 48 MHz ÷ 2 = **24 MHz**, one clock domain. MCU SPI is oversampled
  (SCK, MOSI, CS through 2-flop synchronizers; edges detected at 24 MHz), so MCU SCK must be
  ≤ 3 MHz. Reset comes from a power-on reset counter in `outputFPGA_top`.
- All modules: **asynchronous, active-low** `reset` (`always_ff @(posedge clk, negedge reset)`,
  `if (!reset)`).

## Module map

| Module | Purpose | Location | Status |
|---|---|---|---|
| counter | Counter / divider | `FPGA Shared/counter.sv` | done |
| spiMaster | Generic SPI master | `FPGA Shared/spiMaster.sv` | done, tb written |
| inputFPGA_top | Input FPGA top | `Input FPGA/inputFPGA_top.sv` | done (no pins yet) |
| twoFlopSynchronizer | Input synchronizer | `Input FPGA/twoFlopSynchronizer.sv` | done |
| debouncer / edgeDebouncer | Input debouncing | `Input FPGA/` | done |
| spiFlagger | Change detect + SPI request | `Input FPGA/spiFlagger.sv` | done, tb written |
| outputFpgaPkg | Output FPGA constants + `displayByte` | `Output FPGA/outputFpgaPkg.sv` | planned |
| outputFPGA_top | Output FPGA top | `Output FPGA/outputFPGA_top.sv` | planned |
| spiSlaveRx | MCU SPI bit receiver | `Output FPGA/spiSlaveRx.sv` | planned |
| cmdDecoder | Message parser | `Output FPGA/cmdDecoder.sv` | planned |
| imageRam | 64-image SPRAM store + arbiter | `Output FPGA/imageRam.sv` | planned |
| sh1107Ctrl | Display init + frame streaming | `Output FPGA/sh1107Ctrl.sv` | planned |
| fpgaLink | MCU-side driver for both links | `MCU/fpgaLink.c` | deferred |

Module docs (`docs/modules/<name>.md`) have not been written yet.

## Shared code registry

Check here before writing anything new.

| Name | What it does | Location |
|---|---|---|
| `counter` | Counts 0…MAX with enable; use for timers and clock-enable dividers | `FPGA Shared/counter.sv` |
| `spiMaster` | SPI master, mode 0, MSB first, any width/speed, `spiFlag`/`spiLoad` handshake | `FPGA Shared/spiMaster.sv` |
| `twoFlopSynchronizer` | 2-flop synchronizer, parameter WIDTH | `Input FPGA/twoFlopSynchronizer.sv` (move to `FPGA Shared/` when the Output FPGA needs it) |
| `tbCheckPkg` | Testbench `check()` and `reportResults()` | `FPGA Shared/sim/tbCheckPkg.sv` |
| `spiSlaveModel` | Testbench SPI slave: records words, checks spiMaster timing | `FPGA Shared/sim/spiSlaveModel.sv` |
| `outputFpgaPkg` | Output FPGA constants, SH1107 commands, `displayByte()` | `Output FPGA/outputFpgaPkg.sv` (planned) |
| `mcuSpiBfm` | Testbench: sends Output FPGA protocol messages | `Output FPGA/sim/mcuSpiBfm.sv` (planned) |
| `sh1107Model` | Testbench OLED (wraps `spiSlaveModel`) | `Output FPGA/sim/sh1107Model.sv` (planned) |
| `fpgaLink.h` | MCU copy of protocol constants | `MCU/fpgaLink.h` (deferred) |

## Conventions

- Code style follows the existing Input FPGA code: camelCase names, files named after their
  module, header comment (author, date, purpose), async active-low `reset`.
- Shared modules live in `FPGA Shared/` and are referenced by path from each FPGA project; never
  copy them into an FPGA folder.
- Testbenches live in `<FPGA>/sim/` (or `FPGA Shared/sim/` if shared), are added to Radiant as
  simulation-only, use `tbCheckPkg`, and end with `$stop`.
- Protocol constants exist in two languages: `outputFpgaPkg.sv` and `MCU/fpgaLink.h`.
  Change both together; each file names the other in a comment.
- No magic numbers in HDL: name widths, counts and timings as parameters or package constants.
- One clock domain per FPGA. Anything from outside goes through a 2-flop synchronizer.
- Don't touch `MCU/LUTs.*` as part of FPGA work.
