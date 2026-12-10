//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/6/2026
//Purpose: Tests imageRam: all four SPRAM blocks, edge addresses, read
//         latency, read-after-write, a read colliding with a write, a
//         held read request, and random traffic against a reference copy.
//         Needs Radiant's SPRAM model: vsim -L iCE40UP tb_imageRam

`timescale 1ns/1ps

module tb_imageRam;
    import tbCheckPkg::*;
    import outputFPGA_pkg::*;

    localparam realtime CLK_PERIOD_NS       = 1000.0 / 24.0; // HSOSC 48 MHz / 2
    localparam int      RESET_HOLD_CYCLES   = 5;
    localparam int      READ_LATENCY_CYCLES = 1;  // readValid the cycle after the request
    localparam int      READ_TIMEOUT_CYCLES = 10;
    localparam int      HELD_REQUEST_CYCLES = 10;
    localparam int      RANDOM_OPERATIONS   = 2000;
    localparam realtime TIMEOUT_NS          = 5_000_000.0;
    localparam int      BLOCK_OFFSET_BITS   = SPRAM_ADDRESS_WIDTH;
    localparam logic [SPRAM_ADDRESS_WIDTH-1:0] LAST_BLOCK_ADDRESS = '1;
    localparam logic [SPRAM_ADDRESS_WIDTH-1:0] MIDDLE_BLOCK_ADDRESS = 14'h1234;

    logic                             clk          = 1'b0;
    logic                             reset        = 1'b1;
    logic                             writeEnable  = 1'b0;
    logic [OVERALL_ADDRESS_WIDTH-1:0] writeAddress = '0;
    logic [WORD_WIDTH-1:0]            writeData    = '0;
    logic                             readRequest  = 1'b0;
    logic [OVERALL_ADDRESS_WIDTH-1:0] readAddress  = '0;
    logic                             readValid;
    logic [WORD_WIDTH-1:0]            readData;

    always #(CLK_PERIOD_NS / 2.0) clk = ~clk;

    imageRam dut (
        .reset(reset),
        .clk(clk),
        .writeEnable(writeEnable),
        .writeAddress(writeAddress),
        .writeData(writeData),
        .readRequest(readRequest),
        .readAddress(readAddress),
        .readValid(readValid),
        .readData(readData)
    );

    // Reference copy of everything written, so reads can be checked.
    logic [WORD_WIDTH-1:0] expectedMemory [logic [OVERALL_ADDRESS_WIDTH-1:0]];

    // readValid must never be high two cycles in a row (one word per request).
    logic readValidLastCycle = 1'b0;
    int   doubleValidCycles  = 0;
    always @(posedge clk) begin
        if (readValid === 1'b1 && readValidLastCycle === 1'b1) doubleValidCycles++;
        readValidLastCycle = readValid;
    end

    function automatic logic [OVERALL_ADDRESS_WIDTH-1:0] blockAddress(
            input int block, input logic [SPRAM_ADDRESS_WIDTH-1:0] offset);
        return (block << BLOCK_OFFSET_BITS) | offset;
    endfunction

    // One-cycle write pulse, the way cmdDecoder will drive it.
    task automatic writeWord(input logic [OVERALL_ADDRESS_WIDTH-1:0] address,
                             input logic [WORD_WIDTH-1:0] data);
        @(negedge clk);
        writeEnable  = 1'b1;
        writeAddress = address;
        writeData    = data;
        expectedMemory[address] = data;
        @(negedge clk);
        writeEnable  = 1'b0;
    endtask

    // Hold readRequest until readValid, the way displayOut will. Returns the data
    // and how many cycles after the request readValid came.
    task automatic readWord(input  logic [OVERALL_ADDRESS_WIDTH-1:0] address,
                            output logic [WORD_WIDTH-1:0] data,
                            output int latencyCycles);
        @(negedge clk);
        readRequest   = 1'b1;
        readAddress   = address;
        latencyCycles = 0;
        do begin
            @(negedge clk);
            latencyCycles++;
        end while (readValid !== 1'b1 && latencyCycles < READ_TIMEOUT_CYCLES);
        data        = readData;
        readRequest = 1'b0;
    endtask

    task automatic readAndCheck(input logic [OVERALL_ADDRESS_WIDTH-1:0] address, input string name);
        logic [WORD_WIDTH-1:0] data;
        int latencyCycles;
        readWord(address, data, latencyCycles);
        check(data === expectedMemory[address] && latencyCycles == READ_LATENCY_CYCLES,
              $sformatf("%s: address %h read %h (expected %h), readValid after %0d cycle(s)",
                        name, address, data, expectedMemory[address], latencyCycles));
    endtask

    initial begin
        #(TIMEOUT_NS);
        check(1'b0, "timeout");
        reportResults("tb_imageRam");
        $stop;
    end

    initial begin
        logic [OVERALL_ADDRESS_WIDTH-1:0] addresses[$];
        logic [OVERALL_ADDRESS_WIDTH-1:0] address, otherAddress;
        logic [WORD_WIDTH-1:0] data;
        int latencyCycles, validPulses, mismatches, reads, pick;

        // Reset
        #1 reset = 1'b0;
        repeat (RESET_HOLD_CYCLES) @(negedge clk);
        check(readValid === 1'b0, "readValid is 0 during reset");
        reset = 1'b1;
        repeat (RESET_HOLD_CYCLES) @(negedge clk);
        check(readValid === 1'b0, "readValid stays 0 with no request");

        // Every block, first/middle/last address. The same low address in each
        // block gets a different value, so a wrong block select shows up.
        for (int block = 0; block < SPRAM_BLOCKS; block++) begin
            addresses.push_back(blockAddress(block, '0));
            addresses.push_back(blockAddress(block, MIDDLE_BLOCK_ADDRESS));
            addresses.push_back(blockAddress(block, LAST_BLOCK_ADDRESS));
        end
        foreach (addresses[i]) writeWord(addresses[i], 16'hA000 + i * 16'h0111);
        foreach (addresses[i]) readAndCheck(addresses[i], $sformatf("block %0d", addresses[i] >> BLOCK_OFFSET_BITS));

        // Read straight after a write to the same address
        writeWord(16'h5A5A, 16'h1357);
        readAndCheck(16'h5A5A, "read right after write");
        writeWord(16'h5A5A, 16'h2468);
        readAndCheck(16'h5A5A, "overwrite then read");

        // Read request in the same cycle as a write: the write goes first, the read
        // waits one cycle and still returns its own address's data.
        address      = blockAddress(1, 14'h0042);
        otherAddress = blockAddress(2, 14'h0042);
        writeWord(address, 16'hBEEF);
        @(negedge clk);
        writeEnable  = 1'b1;
        writeAddress = otherAddress;
        writeData    = 16'hCAFE;
        expectedMemory[otherAddress] = 16'hCAFE;
        readRequest  = 1'b1;
        readAddress  = address;
        @(negedge clk);
        writeEnable = 1'b0;
        check(readValid === 1'b0, "collision: readValid not raised in the write's cycle");
        latencyCycles = 1;
        while (readValid !== 1'b1 && latencyCycles < READ_TIMEOUT_CYCLES) begin
            @(negedge clk);
            latencyCycles++;
        end
        check(readData === 16'hBEEF && latencyCycles == READ_LATENCY_CYCLES + 1,
              $sformatf("collision: read waited one cycle (%0d) and returned %h (expected BEEF)",
                        latencyCycles, readData));
        readRequest = 1'b0;
        readAndCheck(otherAddress, "collision: the write itself landed");

        // Same collision, same address: the read must see the newly written value.
        @(negedge clk);
        writeEnable  = 1'b1;
        writeAddress = address;
        writeData    = 16'hF00D;
        expectedMemory[address] = 16'hF00D;
        readRequest  = 1'b1;
        readAddress  = address;
        @(negedge clk);
        writeEnable = 1'b0;
        while (readValid !== 1'b1) @(negedge clk);
        check(readData === 16'hF00D, $sformatf("collision on the same address returns the new value (%h)", readData));
        readRequest = 1'b0;

        // Request held high for many cycles: one-cycle readValid pulses, never two in a row.
        @(negedge clk);
        readRequest = 1'b1;
        readAddress = address;
        validPulses = 0;
        repeat (HELD_REQUEST_CYCLES) begin
            @(negedge clk);
            if (readValid === 1'b1) validPulses++;
        end
        readRequest = 1'b0;
        check(validPulses == HELD_REQUEST_CYCLES / 2,
              $sformatf("held request: %0d readValid pulses in %0d cycles (expected %0d)",
                        validPulses, HELD_REQUEST_CYCLES, HELD_REQUEST_CYCLES / 2));

        // Random traffic against the reference copy
        mismatches = 0;
        reads      = 0;
        for (int i = 0; i < RANDOM_OPERATIONS; i++) begin
            if (expectedMemory.num() == 0 || $urandom_range(1)) begin
                writeWord($urandom, $urandom);
            end else begin
                pick = $urandom_range(expectedMemory.num() - 1);
                void'(expectedMemory.first(address));
                repeat (pick) void'(expectedMemory.next(address));
                readWord(address, data, latencyCycles);
                reads++;
                if (data !== expectedMemory[address] || latencyCycles != READ_LATENCY_CYCLES) begin
                    if (mismatches < 5)
                        $display("  random: address %h read %h, expected %h (latency %0d)",
                                 address, data, expectedMemory[address], latencyCycles);
                    mismatches++;
                end
            end
        end
        check(mismatches == 0, $sformatf("random traffic: %0d reads all correct (%0d mismatches)", reads, mismatches));

        check(doubleValidCycles == 0, "readValid was never high two cycles in a row");
        reportResults("tb_imageRam");
        $stop;
    end
endmodule
