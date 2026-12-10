//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/10/2026
//Purpose: End-to-end test of outputFPGA_top: mcuSpiBfm uploads an
//         image and selects it, and sh1107Model shows it after the
//         next full frame; LED messages drive the active-low LED pins.
//         Display delays are shortened.
//         Needs Radiant's library for HSOSC and SPRAM: vsim -L iCE40UP tb_outputTop

`timescale 1ns/1ps

module tb_outputTop;
    import tbCheckPkg::*;
    import outputFPGA_pkg::*;

    // Radiant's HSOSC model toggles every 10.416 ns at 48 MHz; "0b01" divides by 2.
    localparam realtime HSOSC_HALF_PERIOD_NS  = 10.416;
    localparam int      HSOSC_DIVIDE          = 2;
    localparam realtime CLK_PERIOD_NS         = 2.0 * HSOSC_HALF_PERIOD_NS * HSOSC_DIVIDE;
    localparam realtime HALFPERIOD_NS         = (DISPLAY_SCLK_COUNTER + 1) * CLK_PERIOD_NS;
    localparam int      SHORT_RESET_LOW       = 100;
    localparam int      SHORT_RESET_WAIT      = 100;
    localparam int      SHORT_DISPLAY_ON_WAIT = 200;
    localparam int      STORED_IMAGE          = 7;
    localparam int      SETTLE_CYCLES         = 10;
    localparam realtime MCU_RESET_LOW_NS      = 10_000.0; // resetSPIDevices() holds it low 10 us
    // A select can land between a frame latching its image and the model seeing that
    // frame start, so wait for three frame starts to be sure one whole frame used it.
    localparam int      FRAMES_AFTER_SELECT   = 3;
    localparam realtime TIMEOUT_NS            = 100_000_000.0;

    logic mcuResetN = 1'b0; // the MCU holds the FPGA in reset at startup
    logic mcuSck, mcuMosi, mcuCsN;
    logic oledSclk, oledMosi, oledCsN, oledDc, oledRstN;
    logic [LED_COUNT-1:0] ledN;

    mcuSpiBfm mcu (
        .mcuSck(mcuSck),
        .mcuMosi(mcuMosi),
        .mcuCsN(mcuCsN)
    );

    outputFPGA_top #(
        .RESET_LOW_CYCLES(SHORT_RESET_LOW),
        .RESET_WAIT_CYCLES(SHORT_RESET_WAIT),
        .DISPLAY_ON_WAIT_CYCLES(SHORT_DISPLAY_ON_WAIT)
    ) dut (
        .reset(mcuResetN),
        .mcuSck(mcuSck),
        .mcuMosi(mcuMosi),
        .mcuCsN(mcuCsN),
        .oledSclk(oledSclk),
        .oledMosi(oledMosi),
        .oledCsN(oledCsN),
        .oledDc(oledDc),
        .oledRstN(oledRstN),
        .ledN(ledN)
    );

    sh1107Model #(.HALFPERIOD_NS(HALFPERIOD_NS)) oled (
        .oledSclk(oledSclk),
        .oledMosi(oledMosi),
        .oledCsN(oledCsN),
        .oledDc(oledDc),
        .oledRstN(oledRstN)
    );

    task automatic settle();
        repeat (SETTLE_CYCLES) @(negedge dut.clk);
    endtask

    function automatic int screenMismatches(input logic [WORD_WIDTH-1:0] image[WORDS_PER_IMAGE], input bit blank);
        logic [BYTE_WIDTH-1:0] expected;
        int mismatches = 0;
        for (int page = 0; page < NUM_PAGES; page++)
            for (int column = 0; column < NUM_COLS; column++) begin
                expected = blank ? '0 : displayByte(image[ramAddress(0, column, page)], page[0]);
                if (oled.screen[page][column] !== expected) begin
                    if (mismatches < 5)
                        $display("  screen page %0d column %0d = %h, expected %h", page, column,
                                 oled.screen[page][column], expected);
                    mismatches++;
                end
            end
        return mismatches;
    endfunction

    initial begin
        #(TIMEOUT_NS);
        check(1'b0, "timeout");
        reportResults("tb_outputTop", oled.slave.timingErrors);
        $stop;
    end

    initial begin
        logic [WORD_WIDTH-1:0] image[WORDS_PER_IMAGE];
        int framesNow, wrong;

        // The MCU pulses the reset line low at startup
        #(MCU_RESET_LOW_NS);
        check(ledN === '1 && oledRstN === 1'b0, "during reset: LEDs off, OLED held in reset");
        mcuResetN = 1'b1;
        settle();
        check(ledN === '1, $sformatf("LEDs off after reset (ledN %b)", ledN));

        // LEDs: a 1 in the message drives the pin low
        mcu.sendLeds(3'b101);
        settle();
        check(ledN === 3'b010, $sformatf("LED message 101 -> ledN %b (expected 010)", ledN));

        // Upload while the display runs blank frames
        foreach (image[i]) image[i] = $urandom;
        mcu.storeImage(STORED_IMAGE, image);
        wait (oled.framesStarted >= 2); // the clear frame and at least one blank frame have started
        framesNow = oled.framesStarted;
        wait (oled.framesStarted == framesNow + 1);
        check(screenMismatches(image, 1'b1) == 0, "screen stays blank until an image is selected");

        // Select it: a later full frame shows exactly the uploaded image
        mcu.selectImage(STORED_IMAGE);
        framesNow = oled.framesStarted;
        wait (oled.framesStarted == framesNow + FRAMES_AFTER_SELECT);
        wrong = screenMismatches(image, 1'b0);
        check(wrong == 0, $sformatf("uploaded image %0d is on the screen (%0d bytes wrong)", STORED_IMAGE, wrong));

        mcu.sendLeds(3'b110);
        settle();
        check(ledN === 3'b001, $sformatf("LED message 110 -> ledN %b (expected 001)", ledN));

        check(oled.dcChangesInByte == 0, "D/C never changes while a byte is on the wire");
        reportResults("tb_outputTop", oled.slave.timingErrors);
        $stop;
    end
endmodule
