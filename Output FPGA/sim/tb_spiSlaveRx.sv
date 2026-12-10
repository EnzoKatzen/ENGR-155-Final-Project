//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/10/2026
//Purpose: Tests spiSlaveRx with mcuSpiBfm at the fastest allowed SCK
//         (3 MHz) and random start phase: every bit arrives once and in
//         order, messageStart comes once per message before its first
//         bit, and SCK with CS high is ignored.

`timescale 1ns/1ps

module tb_spiSlaveRx;
    import tbCheckPkg::*;
    import outputFPGA_pkg::*;

    localparam realtime CLK_PERIOD_NS       = 1000.0 / 24.0; // HSOSC 48 MHz / 2
    localparam int      RESET_HOLD_CYCLES   = 5;
    localparam int      IDLE_CHECK_CYCLES   = 50;
    localparam int      SETTLE_CYCLES       = 5;   // synchronizer + output register, with margin
    localparam int      RANDOM_MESSAGES     = 100;
    localparam int      MAX_MESSAGE_BITS    = 40;
    localparam int      IDLE_SCK_PULSES     = 20;
    localparam realtime TIMEOUT_NS          = 5_000_000.0;

    logic clk   = 1'b0;
    logic reset = 1'b1;
    logic mcuSck, mcuMosi, mcuCsN;
    logic bitValid, bitValue, messageStart, messageActive;

    always #(CLK_PERIOD_NS / 2.0) clk = ~clk;

    mcuSpiBfm mcu (
        .mcuSck(mcuSck),
        .mcuMosi(mcuMosi),
        .mcuCsN(mcuCsN)
    );

    spiSlaveRx dut (
        .clk(clk),
        .reset(reset),
        .mcuSck(mcuSck),
        .mcuMosi(mcuMosi),
        .mcuCsN(mcuCsN),
        .bitValid(bitValid),
        .bitValue(bitValue),
        .messageStart(messageStart),
        .messageActive(messageActive)
    );

    // Everything the DUT reports, in order.
    bit receivedBits[$];
    int bitsAtMessageStart[$]; // receivedBits.size() at each messageStart
    int bitsWhileInactive  = 0;
    int doubleValidCycles  = 0;
    bit bitValidLastCycle  = 1'b0;

    always @(posedge clk) if (reset) begin
        if (messageStart === 1'b1) bitsAtMessageStart.push_back(receivedBits.size());
        if (bitValid === 1'b1) begin
            receivedBits.push_back(bitValue);
            if (messageActive !== 1'b1) bitsWhileInactive++;
            if (bitValidLastCycle) doubleValidCycles++;
        end
        bitValidLastCycle = (bitValid === 1'b1);
    end

    initial begin
        #(TIMEOUT_NS);
        check(1'b0, "timeout");
        reportResults("tb_spiSlaveRx");
        $stop;
    end

    initial begin
        bit message[$];
        int bitsBefore, startsBefore, mismatches, wrongStarts;

        // Reset
        #1 reset = 1'b0;
        repeat (RESET_HOLD_CYCLES) @(negedge clk);
        check(bitValid === 1'b0 && messageStart === 1'b0 && messageActive === 1'b0,
              "outputs are 0 during reset");
        reset = 1'b1;
        repeat (IDLE_CHECK_CYCLES) @(negedge clk);
        check(bitsAtMessageStart.size() == 0 && messageActive === 1'b0,
              "after reset: no messageStart and messageActive is 0 while CS is high");

        // SCK toggling with CS high is ignored
        mcu.toggleSckWithoutCs(IDLE_SCK_PULSES);
        repeat (SETTLE_CYCLES) @(negedge clk);
        check(receivedBits.size() == 0 && bitsAtMessageStart.size() == 0,
              $sformatf("SCK with CS high: %0d bits, %0d message starts (expected none)",
                        receivedBits.size(), bitsAtMessageStart.size()));

        // Random messages, random lengths, random phase against clk
        mismatches  = 0;
        wrongStarts = 0;
        for (int m = 0; m < RANDOM_MESSAGES; m++) begin
            message.delete();
            repeat ($urandom_range(1, MAX_MESSAGE_BITS)) message.push_back($urandom_range(1));
            bitsBefore   = receivedBits.size();
            startsBefore = bitsAtMessageStart.size();
            mcu.sendBits(message, 1'b0);
            repeat (SETTLE_CYCLES) @(negedge clk);
            if (receivedBits.size() != bitsBefore + message.size()) mismatches++;
            else foreach (message[i]) if (receivedBits[bitsBefore + i] != message[i]) begin
                mismatches++;
                break;
            end
            if (bitsAtMessageStart.size() != startsBefore + 1 || bitsAtMessageStart[startsBefore] != bitsBefore)
                wrongStarts++;
        end
        check(mismatches == 0, $sformatf("%0d random messages: every bit once, in order (%0d wrong)",
                                         RANDOM_MESSAGES, mismatches));
        check(wrongStarts == 0, $sformatf("one messageStart per message, before its first bit (%0d wrong)",
                                          wrongStarts));

        // SCK with CS high again, after traffic
        bitsBefore = receivedBits.size();
        mcu.toggleSckWithoutCs(IDLE_SCK_PULSES);
        repeat (SETTLE_CYCLES) @(negedge clk);
        check(receivedBits.size() == bitsBefore, "SCK with CS high after traffic: no bits");

        check(bitsWhileInactive == 0, "bitValid never high while messageActive is 0");
        check(doubleValidCycles == 0, "bitValid is one clk wide per SCK edge");
        reportResults("tb_spiSlaveRx");
        $stop;
    end
endmodule
