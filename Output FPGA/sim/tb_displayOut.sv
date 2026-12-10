//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/10/2026
//Purpose: Tests displayOut + imageRam against sh1107Model: reset pulse
//         length, the init list with D/C = 0, the clear frame, the wait
//         after display on, blank frames until an image is selected, a
//         full frame matching the image, and an image change that only
//         takes effect at a frame boundary. Delays are shortened.
//         Needs Radiant's SPRAM model: vsim -L iCE40UP tb_displayOut

`timescale 1ns/1ps

module tb_displayOut;
    import tbCheckPkg::*;
    import outputFPGA_pkg::*;

    localparam realtime CLK_PERIOD_NS          = 1000.0 / 24.0; // HSOSC 48 MHz / 2
    localparam realtime HALFPERIOD_NS          = (DISPLAY_SCLK_COUNTER + 1) * CLK_PERIOD_NS;
    localparam int      RESET_HOLD_CYCLES      = 5;
    localparam int      SHORT_RESET_LOW        = 100;
    localparam int      SHORT_RESET_WAIT       = 100;
    localparam int      SHORT_DISPLAY_ON_WAIT  = 200;
    localparam int      FIRST_IMAGE            = 5;
    localparam int      SECOND_IMAGE           = 9;
    localparam int      FRAME_BYTES            = NUM_PAGES * PAGE_BYTES;
    localparam int      CLEAR_START            = INIT_LENGTH;               // byte index of the clear frame
    localparam int      DISPLAY_ON_INDEX       = CLEAR_START + FRAME_BYTES;  // byte index of AF
    localparam realtime TIMEOUT_NS             = 100_000_000.0;

    logic clk   = 1'b0;
    logic reset = 1'b1;
    logic [NUM_IMAGES_WIDTH-1:0]      selectedImage = '0;
    logic                             imageSelected = 1'b0;
    logic                             writeEnable   = 1'b0;
    logic [OVERALL_ADDRESS_WIDTH-1:0] writeAddress  = '0;
    logic [WORD_WIDTH-1:0]            writeData     = '0;
    logic                             readRequest, readValid;
    logic [OVERALL_ADDRESS_WIDTH-1:0] readAddress;
    logic [WORD_WIDTH-1:0]            readData;
    logic oledSclk, oledMosi, oledCsN, oledDc, oledRstN;

    always #(CLK_PERIOD_NS / 2.0) clk = ~clk;

    imageRam ram (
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

    displayOut #(
        .RESET_LOW_CYCLES(SHORT_RESET_LOW),
        .RESET_WAIT_CYCLES(SHORT_RESET_WAIT),
        .DISPLAY_ON_WAIT_CYCLES(SHORT_DISPLAY_ON_WAIT)
    ) dut (
        .clk(clk),
        .reset(reset),
        .selectedImage(selectedImage),
        .imageSelected(imageSelected),
        .readRequest(readRequest),
        .readAddress(readAddress),
        .readValid(readValid),
        .readData(readData),
        .oledSclk(oledSclk),
        .oledMosi(oledMosi),
        .oledCsN(oledCsN),
        .oledDc(oledDc),
        .oledRstN(oledRstN)
    );

    sh1107Model #(.HALFPERIOD_NS(HALFPERIOD_NS)) oled (
        .oledSclk(oledSclk),
        .oledMosi(oledMosi),
        .oledCsN(oledCsN),
        .oledDc(oledDc),
        .oledRstN(oledRstN)
    );

    // What was written to each test image, word index = RAM address within the image.
    logic [WORD_WIDTH-1:0] imageWords [NUM_IMAGES][WORDS_PER_IMAGE];

    task automatic writeImage(input int image);
        for (int i = 0; i < WORDS_PER_IMAGE; i++) begin
            imageWords[image][i] = $urandom;
            @(negedge clk);
            writeEnable  = 1'b1;
            writeAddress = {NUM_IMAGES_WIDTH'(image), WORD_INDEX_WIDTH'(i)};
            writeData    = imageWords[image][i];
            @(negedge clk);
            writeEnable  = 1'b0;
        end
    endtask

    // Counts screen bytes that differ from the image (or from blank when image < 0).
    function automatic int screenMismatches(input int image);
        logic [BYTE_WIDTH-1:0] expected;
        int mismatches = 0;
        for (int page = 0; page < NUM_PAGES; page++)
            for (int column = 0; column < NUM_COLS; column++) begin
                expected = (image < 0) ? '0 : displayByte(imageWords[image][ramAddress(0, column, page)], page[0]);
                if (oled.screen[page][column] !== expected) begin
                    if (mismatches < 5)
                        $display("  screen page %0d column %0d = %h, expected %h", page, column,
                                 oled.screen[page][column], expected);
                    mismatches++;
                end
            end
        return mismatches;
    endfunction

    task automatic waitForBytes(input int count);
        wait (oled.byteCount >= count);
    endtask

    initial begin
        #(TIMEOUT_NS);
        check(1'b0, "timeout");
        reportResults("tb_displayOut", oled.slave.timingErrors);
        $stop;
    end

    initial begin
        int wrong, framesNow;
        logic [BYTE_WIDTH-1:0] expected;
        bit expectedIsData;

        // Reset, then load two images while the display starts up (writes win over reads)
        #1 reset = 1'b0;
        repeat (RESET_HOLD_CYCLES) @(negedge clk);
        reset = 1'b1;
        writeImage(FIRST_IMAGE);
        writeImage(SECOND_IMAGE);

        // Reset pulse and init list
        waitForBytes(INIT_LENGTH);
        check(oled.resetLowTime >= SHORT_RESET_LOW * CLK_PERIOD_NS,
              $sformatf("oledRstN low for %0.0f ns (at least %0.0f)", oled.resetLowTime,
                        SHORT_RESET_LOW * CLK_PERIOD_NS));
        check(oled.bytesDuringReset == 0, "no bytes sent while oledRstN is low");
        wrong = 0;
        for (int i = 0; i < INIT_LENGTH; i++)
            if (oled.bytes[i] !== displayInitByte(i) || oled.byteIsData[i] !== 1'b0) wrong++;
        check(wrong == 0, $sformatf("first %0d bytes are the init list with D/C = 0 (%0d wrong)", INIT_LENGTH, wrong));

        // Clear frame: per page B0|p, 00, 10 as commands, then 128 blank data bytes; then AF
        waitForBytes(DISPLAY_ON_INDEX + 1);
        wrong = 0;
        for (int i = 0; i < FRAME_BYTES; i++) begin
            int page, pageByte;
            page     = i / PAGE_BYTES;
            pageByte = i % PAGE_BYTES;
            case (pageByte)
                0:       expected = CMD_SET_PAGE | page;
                1:       expected = CMD_COLUMN_LOW;
                2:       expected = CMD_COLUMN_HIGH;
                default: expected = '0;
            endcase
            expectedIsData = (pageByte >= PAGE_HEADER_BYTES);
            if (oled.bytes[CLEAR_START + i] !== expected || oled.byteIsData[CLEAR_START + i] !== expectedIsData) begin
                if (wrong < 5)
                    $display("  clear byte %0d = %h dc %b, expected %h dc %b", i, oled.bytes[CLEAR_START + i],
                             oled.byteIsData[CLEAR_START + i], expected, expectedIsData);
                wrong++;
            end
        end
        check(wrong == 0, $sformatf("clear frame: %0d bytes, headers then blank data (%0d wrong)", FRAME_BYTES, wrong));
        check(screenMismatches(-1) == 0, "after the clear frame the screen is all off");
        check(oled.bytes[DISPLAY_ON_INDEX] === CMD_DISPLAY_ON && oled.byteIsData[DISPLAY_ON_INDEX] === 1'b0,
              $sformatf("display on (AF) follows the clear frame (got %h)", oled.bytes[DISPLAY_ON_INDEX]));

        // Wait after display on
        waitForBytes(DISPLAY_ON_INDEX + 2);
        check(oled.byteTimes[DISPLAY_ON_INDEX + 1] - oled.byteTimes[DISPLAY_ON_INDEX] >= SHORT_DISPLAY_ON_WAIT * CLK_PERIOD_NS,
              $sformatf("waited %0.0f ns after AF (at least %0.0f)",
                        oled.byteTimes[DISPLAY_ON_INDEX + 1] - oled.byteTimes[DISPLAY_ON_INDEX],
                        SHORT_DISPLAY_ON_WAIT * CLK_PERIOD_NS));

        // No image selected yet: a whole frame after AF is still blank
        framesNow = oled.framesStarted;
        wait (oled.framesStarted == framesNow + 1);
        check(screenMismatches(-1) == 0, "blank frames while imageSelected = 0");

        // Select right after a frame starts. That frame already took the old (blank) setting,
        // the next one takes the image, and it is complete when the one after starts.
        @(oled.framesStarted);
        framesNow     = oled.framesStarted;
        selectedImage = FIRST_IMAGE;
        imageSelected = 1'b1;
        wait (oled.framesStarted == framesNow + 2);
        wrong = screenMismatches(FIRST_IMAGE);
        check(wrong == 0, $sformatf("a full frame shows image %0d (%0d bytes wrong)", FIRST_IMAGE, wrong));

        // Change the image halfway down a frame: that frame stays the old image, the next is new
        @(oled.framesStarted);
        framesNow = oled.framesStarted;
        wait (oled.page == NUM_PAGES / 2);
        selectedImage = SECOND_IMAGE;
        wait (oled.framesStarted == framesNow + 1);
        wrong = screenMismatches(FIRST_IMAGE);
        check(wrong == 0, $sformatf("frame in progress during the change is all image %0d (%0d bytes wrong)",
                                     FIRST_IMAGE, wrong));
        wait (oled.framesStarted == framesNow + 2);
        wrong = screenMismatches(SECOND_IMAGE);
        check(wrong == 0, $sformatf("next frame shows image %0d (%0d bytes wrong)", SECOND_IMAGE, wrong));

        check(oled.dcChangesInByte == 0, "D/C never changes while a byte is on the wire");
        reportResults("tb_displayOut", oled.slave.timingErrors);
        $stop;
    end
endmodule
