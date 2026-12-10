//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/10/2026
//Purpose: Tests cmdDecoder fed by mcuSpiBfm through spiSlaveRx:
//         LED and select messages, a full image store (1024 writes at
//         the right addresses), an aborted store, the undefined code,
//         and messages sent back to back.

`timescale 1ns/1ps

module tb_cmdDecoder;
    import tbCheckPkg::*;
    import outputFPGA_pkg::*;

    localparam realtime CLK_PERIOD_NS     = 1000.0 / 24.0; // HSOSC 48 MHz / 2
    localparam int      RESET_HOLD_CYCLES = 5;
    localparam int      SETTLE_CYCLES     = 10; // synchronizer + spiSlaveRx + decoder, with margin
    localparam int      STORE_IMAGE       = 9;
    localparam int      ABORT_BITS        = 100; // total bits of the aborted store, header included
    localparam int      ABORT_WORDS       = (ABORT_BITS - CODE_WIDTH - NUM_IMAGES_WIDTH) / WORD_WIDTH;
    localparam int      ABORT_IMAGE       = 20;
    localparam int      UNDEFINED_BITS    = 64;
    localparam realtime TIMEOUT_NS        = 20_000_000.0;

    logic clk   = 1'b0;
    logic reset = 1'b1;
    logic mcuSck, mcuMosi, mcuCsN;
    logic bitValid, bitValue, messageStart;
    logic [LED_COUNT-1:0]             ledState;
    logic [NUM_IMAGES_WIDTH-1:0]      selectedImage;
    logic                             imageSelected, writeEnable;
    logic [OVERALL_ADDRESS_WIDTH-1:0] writeAddress;
    logic [WORD_WIDTH-1:0]            writeData;

    always #(CLK_PERIOD_NS / 2.0) clk = ~clk;

    mcuSpiBfm mcu (
        .mcuSck(mcuSck),
        .mcuMosi(mcuMosi),
        .mcuCsN(mcuCsN)
    );

    spiSlaveRx receiver (
        .clk(clk),
        .reset(reset),
        .mcuSck(mcuSck),
        .mcuMosi(mcuMosi),
        .mcuCsN(mcuCsN),
        .bitValid(bitValid),
        .bitValue(bitValue),
        .messageStart(messageStart),
        .messageActive()
    );

    cmdDecoder dut (
        .clk(clk),
        .reset(reset),
        .bitValid(bitValid),
        .bitValue(bitValue),
        .messageStart(messageStart),
        .ledState(ledState),
        .selectedImage(selectedImage),
        .imageSelected(imageSelected),
        .writeEnable(writeEnable),
        .writeAddress(writeAddress),
        .writeData(writeData)
    );

    // Every write the decoder makes, in order.
    logic [OVERALL_ADDRESS_WIDTH-1:0] writeAddresses[$];
    logic [WORD_WIDTH-1:0]            writeWords[$];
    int doubleWriteCycles = 0;
    bit writeLastCycle    = 1'b0;

    always @(posedge clk) if (reset) begin
        if (writeEnable === 1'b1) begin
            writeAddresses.push_back(writeAddress);
            writeWords.push_back(writeData);
            if (writeLastCycle) doubleWriteCycles++;
        end
        writeLastCycle = (writeEnable === 1'b1);
    end

    task automatic settle();
        repeat (SETTLE_CYCLES) @(negedge clk);
    endtask

    initial begin
        #(TIMEOUT_NS);
        check(1'b0, "timeout");
        reportResults("tb_cmdDecoder");
        $stop;
    end

    initial begin
        logic [WORD_WIDTH-1:0] image[WORDS_PER_IMAGE];
        bit message[$];
        int writesBefore, mismatches;

        // Reset
        #1 reset = 1'b0;
        repeat (RESET_HOLD_CYCLES) @(negedge clk);
        reset = 1'b1;
        settle();
        check(ledState === '0 && imageSelected === 1'b0 && writeEnable === 1'b0,
              "after reset: LEDs off, no image selected, no writes");

        // LEDs: 00 abc, padded to a byte. The padding must not change anything.
        mcu.sendLeds(3'b101);
        settle();
        check(ledState === 3'b101, $sformatf("LED message 101 -> ledState %b", ledState));
        mcu.sendLeds(3'b010);
        settle();
        check(ledState === 3'b010, $sformatf("LED message 010 -> ledState %b", ledState));
        check(imageSelected === 1'b0 && writeAddresses.size() == 0, "LED messages change nothing else");

        // Select: 10 iiiiii
        mcu.selectImage(5);
        settle();
        check(selectedImage === 5 && imageSelected === 1'b1,
              $sformatf("select 5 -> selectedImage %0d, imageSelected %b", selectedImage, imageSelected));
        check(ledState === 3'b010, "select leaves the LEDs alone");

        // Full store: 1024 writes, addresses {image, 0..1023} in order
        foreach (image[i]) image[i] = $urandom;
        writesBefore = writeAddresses.size();
        mcu.storeImage(STORE_IMAGE, image);
        settle();
        check(writeAddresses.size() - writesBefore == WORDS_PER_IMAGE,
              $sformatf("store: %0d writes (expected %0d)", writeAddresses.size() - writesBefore, WORDS_PER_IMAGE));
        mismatches = 0;
        for (int i = 0; i < WORDS_PER_IMAGE && writesBefore + i < writeAddresses.size(); i++)
            if (writeAddresses[writesBefore + i] !== {NUM_IMAGES_WIDTH'(STORE_IMAGE), WORD_INDEX_WIDTH'(i)} ||
                writeWords[writesBefore + i] !== image[i]) begin
                if (mismatches < 5)
                    $display("  write %0d: address %h data %h, expected %h %h", i,
                             writeAddresses[writesBefore + i], writeWords[writesBefore + i],
                             {NUM_IMAGES_WIDTH'(STORE_IMAGE), WORD_INDEX_WIDTH'(i)}, image[i]);
                mismatches++;
            end
        check(mismatches == 0, $sformatf("store: every address and word matches (%0d wrong)", mismatches));
        check(selectedImage === 5 && ledState === 3'b010, "store leaves select and LEDs alone");

        // Aborted store: CS goes high after ABORT_BITS bits. Only the complete words land,
        // and the next message still parses from its own start.
        message.delete();
        for (int i = CODE_WIDTH - 1; i >= 0; i--) message.push_back(CODE_STORE_IMAGE[i]);
        for (int i = NUM_IMAGES_WIDTH - 1; i >= 0; i--) message.push_back(ABORT_IMAGE[i]);
        while (message.size() < ABORT_BITS) message.push_back($urandom_range(1));
        writesBefore = writeAddresses.size();
        mcu.sendBits(message, 1'b0);
        settle();
        check(writeAddresses.size() - writesBefore == ABORT_WORDS,
              $sformatf("aborted store: %0d writes (expected %0d)", writeAddresses.size() - writesBefore, ABORT_WORDS));
        mcu.selectImage(12);
        settle();
        check(selectedImage === 12, $sformatf("select after an aborted store works (selectedImage %0d)", selectedImage));
        check(writeAddresses.size() - writesBefore == ABORT_WORDS, "select after the abort writes nothing");

        // Undefined code 11 followed by random bits: nothing changes
        message.delete();
        for (int i = CODE_WIDTH - 1; i >= 0; i--) message.push_back(CODE_UNDEFINED[i]);
        repeat (UNDEFINED_BITS) message.push_back($urandom_range(1));
        writesBefore = writeAddresses.size();
        mcu.sendBits(message);
        settle();
        check(ledState === 3'b010 && selectedImage === 12 && writeAddresses.size() == writesBefore,
              "code 11 with random bits changes nothing");

        // Back to back (only the minimum CS-high time between them)
        mcu.sendLeds(3'b011);
        mcu.selectImage(33);
        settle();
        check(ledState === 3'b011 && selectedImage === 33,
              $sformatf("back to back: ledState %b (expected 011), selectedImage %0d (expected 33)",
                        ledState, selectedImage));

        check(doubleWriteCycles == 0, "writeEnable is always a one-clk pulse");
        reportResults("tb_cmdDecoder");
        $stop;
    end
endmodule
