//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/10/2026
//Purpose: Testbench-only MCU. Drives the Output FPGA's SPI pins
//         (mode 0, MSB first) and sends protocol messages, one per
//         CS-low, padded to whole bytes. Each message starts at a
//         random offset so tests are not lined up with clk.

`timescale 1ns/1ps

module mcuSpiBfm
    import outputFPGA_pkg::*;
#(
    parameter realtime HALFPERIOD_NS = 1000.0 / 6.0 // 3 MHz SCK, the fastest spiSlaveRx allows
)(
    output logic mcuSck  = 1'b0,
    output logic mcuMosi = 1'b0,
    output logic mcuCsN  = 1'b1
);
    localparam int      MAX_START_OFFSET_PS = 100_000; // up to 100 ns of random start phase
    localparam realtime PS_PER_NS           = 1000.0;

    int messagesSent = 0;

    task automatic randomDelay();
        #($urandom_range(MAX_START_OFFSET_PS) / PS_PER_NS);
    endtask

    // One CS-low transaction. padToByte adds zero bits up to a whole byte, the way the
    // MCU's 8-bit SPI sends every message; raw messages (aborted stores) skip it.
    task automatic sendBits(input bit bits[$], input bit padToByte = 1'b1);
        if (padToByte) while (bits.size() % BYTE_WIDTH != 0) bits.push_back(1'b0);
        randomDelay();
        mcuCsN = 1'b0;
        foreach (bits[i]) begin
            mcuMosi = bits[i];            // set up on the falling edge (or after CS falls)
            #(HALFPERIOD_NS) mcuSck = 1'b1;
            #(HALFPERIOD_NS) mcuSck = 1'b0;
        end
        #(HALFPERIOD_NS) mcuCsN = 1'b1;
        mcuMosi = 1'b0;
        #(HALFPERIOD_NS);
        messagesSent++;
    endtask

    // SCK pulses with CS high: spiSlaveRx must ignore them.
    task automatic toggleSckWithoutCs(input int pulses);
        randomDelay();
        repeat (pulses) begin
            mcuMosi = $urandom_range(1);
            #(HALFPERIOD_NS) mcuSck = 1'b1;
            #(HALFPERIOD_NS) mcuSck = 1'b0;
        end
    endtask

    function automatic void appendField(ref bit bits[$], input logic [WORD_WIDTH-1:0] value, input int width);
        for (int i = width - 1; i >= 0; i--) bits.push_back(value[i]); // MSB first
    endfunction

    task automatic sendLeds(input logic [LED_COUNT-1:0] leds);
        bit bits[$];
        appendField(bits, CODE_SET_LEDS, CODE_WIDTH);
        appendField(bits, leds, LED_COUNT);
        sendBits(bits);
    endtask

    task automatic selectImage(input int image);
        bit bits[$];
        appendField(bits, CODE_SELECT_IMAGE, CODE_WIDTH);
        appendField(bits, image, NUM_IMAGES_WIDTH);
        sendBits(bits);
    endtask

    // words[i] is word i in arrival order (column-major, 8 words per column), which is
    // also its RAM address within the image.
    task automatic storeImage(input int image, input logic [WORD_WIDTH-1:0] words[WORDS_PER_IMAGE]);
        bit bits[$];
        appendField(bits, CODE_STORE_IMAGE, CODE_WIDTH);
        appendField(bits, image, NUM_IMAGES_WIDTH);
        foreach (words[i]) appendField(bits, words[i], WORD_WIDTH);
        sendBits(bits);
    endtask
endmodule
