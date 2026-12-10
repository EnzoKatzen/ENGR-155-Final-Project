//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/10/2026
//Purpose: Testbench-only SH1107 OLED. Uses spiSlaveModel for byte
//         capture and SPI timing checks, samples D/C on the 8th SCLK
//         rise like the real chip, logs every byte, and keeps a
//         screen of what page-addressed data writes would show.

`timescale 1ns/1ps

module sh1107Model
    import outputFPGA_pkg::*;
#(
    parameter realtime HALFPERIOD_NS = 166.667
)(
    input logic oledSclk,
    input logic oledMosi,
    input logic oledCsN,
    input logic oledDc,
    input logic oledRstN
);
    localparam logic [BYTE_WIDTH-1:0] COMMAND_GROUP_MASK = 8'hF0; // high nibble picks the command
    localparam logic [BYTE_WIDTH-1:0] COLUMN_HIGH_BITS   = 8'h07; // 10|c[6:4]
    localparam logic [BYTE_WIDTH-1:0] COLUMN_LOW_BITS    = 8'h0F; // 00|c[3:0]
    localparam logic [BYTE_WIDTH-1:0] PAGE_BITS          = 8'h0F; // B0|page
    localparam int                    COLUMN_HIGH_SHIFT  = 4;     // 10|c[6:4] holds column bits 6:4

    spiSlaveModel #(.DATAWIDTH(BYTE_WIDTH), .HALFPERIOD_NS(HALFPERIOD_NS)) slave (
        .sclk(oledSclk),
        .ce(oledCsN),
        .mosi(oledMosi)
    );

    // Read by the testbenches.
    logic [BYTE_WIDTH-1:0] screen [NUM_PAGES][NUM_COLS]; // X until written
    logic [BYTE_WIDTH-1:0] bytes[$];       // every complete byte, in order
    bit                    byteIsData[$];  // D/C sampled for each entry of bytes
    realtime               byteTimes[$];   // when each byte's CS rose
    int  byteCount         = 0;
    int  framesStarted     = 0;   // count of "set page 0" commands
    int  bytesDuringReset  = 0;
    int  dcChangesInByte   = 0;   // D/C moved between a byte's first and 8th SCLK rise
    realtime resetLowTime  = 0.0; // how long RST was last held low
    int  page   = 0;
    int  column = 0;

    int  sclkRises    = 0;
    bit  dcAtFirstBit = 1'b0;
    bit  dcSampled    = 1'b0;
    realtime resetFallTime = 0.0;

    always @(negedge oledRstN) resetFallTime = $realtime;
    always @(posedge oledRstN) resetLowTime = $realtime - resetFallTime;

    always @(negedge oledCsN) sclkRises = 0;

    always @(posedge oledSclk) if (oledCsN === 1'b0) begin
        sclkRises++;
        if (sclkRises == 1) dcAtFirstBit = oledDc;
        if (sclkRises == BYTE_WIDTH) begin
            dcSampled = oledDc;
            if (oledDc !== dcAtFirstBit) dcChangesInByte++;
        end
    end

    // A complete byte from spiSlaveModel: decode it the way the SH1107 would.
    // Command parameter bytes (e.g. the 50 after D5) are not tracked, so the init
    // list can move page/column; every frame sets both before its data anyway.
    always @(slave.wordCount) begin
        logic [BYTE_WIDTH-1:0] value;
        value = slave.words[slave.wordCount - 1];
        if (slave.bitCounts[slave.wordCount - 1] == BYTE_WIDTH) begin
            if (oledRstN !== 1'b1) bytesDuringReset++;
            bytes.push_back(value);
            byteIsData.push_back(dcSampled);
            byteTimes.push_back($realtime);
            if (dcSampled) begin
                screen[page][column] = value;
                column = (column + 1) % NUM_COLS; // column auto-increments in page mode
            end else if ((value & COMMAND_GROUP_MASK) == CMD_SET_PAGE) begin
                page = value & PAGE_BITS;
                if (page == 0) framesStarted++;
            end else if ((value & COMMAND_GROUP_MASK) == CMD_COLUMN_LOW)
                column = (column & ~int'(COLUMN_LOW_BITS)) | (value & COLUMN_LOW_BITS);
            else if ((value & COMMAND_GROUP_MASK) == CMD_COLUMN_HIGH)
                column = (column & int'(COLUMN_LOW_BITS)) | ((value & COLUMN_HIGH_BITS) << COLUMN_HIGH_SHIFT);
            byteCount++; // updated last so a testbench waiting on it sees the new entry
        end
    end
endmodule
