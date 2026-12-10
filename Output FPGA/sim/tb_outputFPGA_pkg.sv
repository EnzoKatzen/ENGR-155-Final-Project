//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/6/2026
//Purpose: Checks the outputFPGA_pkg functions against reference models
//         written from the pixel layout in ARCHITECTURE.md, not from the
//         functions' own formulas: ramAddress (every input combination),
//         displayByte (every single-bit word plus random words), and
//         displayInitByte (the 22-byte SH1107 init list).

`timescale 1ns/1ps

module tb_outputFPGA_pkg;
    import tbCheckPkg::*;
    import outputFPGA_pkg::*;

    localparam int RANDOM_WORD_COUNT  = 1000;
    localparam int INIT_INDEX_COUNT   = 1 << INIT_LENGTH_WIDTH;
    localparam logic [BYTE_WIDTH-1:0] NOP        = 8'hE3;

    // SH1107 init sequence, ZJY-2828TSWIG01 spec section 4.5 (without clear and AF).
    localparam logic [BYTE_WIDTH-1:0] EXPECTED_INIT [INIT_LENGTH] = '{
        8'hAE, 8'hD5, 8'h50, 8'h20, 8'h81, 8'h4F, 8'hAD, 8'h8A, 8'hA0, 8'hC0, 8'hDC,
        8'h00, 8'hD3, 8'h60, 8'hD9, 8'h22, 8'hDB, 8'h35, 8'hA8, 8'h7F, 8'hA4, 8'hA6
    };

    // Word index in arrival order: 8 words per column, columns left to right.
    function automatic int expectedRamAddress(input int image, input int column, input int page);
        return image * WORDS_PER_IMAGE + column * WORDS_PER_COL + page / 2;
    endfunction

    // Display bit k of page p is pixel y = 8p + k. Inside a RAM word, pixel y sits
    // at bit 15 - (y mod 16), so for page parity q that is bit 15 - 8q - k.
    function automatic logic [BYTE_WIDTH-1:0] expectedDisplayByte(input logic [WORD_WIDTH-1:0] word,
                                                       input logic pageIsOdd);
        logic [BYTE_WIDTH-1:0] result;
        for (int k = 0; k < BYTE_WIDTH; k++)
            result[k] = word[WORD_WIDTH - 1 - BYTE_WIDTH * pageIsOdd - k];
        return result;
    endfunction

    initial begin
        int mismatches;
        logic [WORD_WIDTH-1:0] word;

        // ramAddress: every (image, column, page)
        mismatches = 0;
        for (int image = 0; image < NUM_IMAGES; image++)
            for (int column = 0; column < NUM_COLS; column++)
                for (int page = 0; page < NUM_PAGES; page++)
                    if (ramAddress(image, column, page) !== expectedRamAddress(image, column, page)) begin
                        if (mismatches < 5)
                            $display("  ramAddress(%0d, %0d, %0d) = %h, expected %h", image, column, page,
                                     ramAddress(image, column, page), expectedRamAddress(image, column, page));
                        mismatches++;
                    end
        check(mismatches == 0, $sformatf("ramAddress matches for all %0d inputs (%0d mismatches)",
                                         NUM_IMAGES * NUM_COLS * NUM_PAGES, mismatches));
        check(ramAddress(NUM_IMAGES - 1, NUM_COLS - 1, NUM_PAGES - 1) == {OVERALL_ADDRESS_WIDTH{1'b1}},
              "last image/column/page is the last RAM word");

        // displayByte: each single set bit, both page parities
        mismatches = 0;
        for (int bitIndex = 0; bitIndex < WORD_WIDTH; bitIndex++)
            for (int pageIsOdd = 0; pageIsOdd < 2; pageIsOdd++) begin
                word = 1 << bitIndex;
                if (displayByte(word, pageIsOdd) !== expectedDisplayByte(word, pageIsOdd)) begin
                    $display("  displayByte(%b, odd=%0d) = %b, expected %b", word, pageIsOdd,
                             displayByte(word, pageIsOdd), expectedDisplayByte(word, pageIsOdd));
                    mismatches++;
                end
            end
        check(mismatches == 0, "displayByte correct for every single-bit word, even and odd pages");
        check(displayByte(16'h8000, 1'b0) == 8'h01, "top pixel of an even page lands on D0");
        check(displayByte(16'h0080, 1'b1) == 8'h01, "top pixel of an odd page lands on D0");

        mismatches = 0;
        for (int i = 0; i < RANDOM_WORD_COUNT; i++) begin
            word = $urandom;
            for (int pageIsOdd = 0; pageIsOdd < 2; pageIsOdd++)
                if (displayByte(word, pageIsOdd) !== expectedDisplayByte(word, pageIsOdd)) mismatches++;
        end
        check(mismatches == 0, $sformatf("displayByte correct for %0d random words", RANDOM_WORD_COUNT));

        // displayInitByte
        check(INIT_LENGTH == 22, "INIT_LENGTH is 22");
        mismatches = 0;
        for (int index = 0; index < INIT_LENGTH; index++)
            if (displayInitByte(index) !== EXPECTED_INIT[index]) begin
                $display("  displayInitByte(%0d) = %h, expected %h", index,
                         displayInitByte(index), EXPECTED_INIT[index]);
                mismatches++;
            end
        check(mismatches == 0, "displayInitByte returns the 22-byte init list in order");
        mismatches = 0;
        for (int index = INIT_LENGTH; index < INIT_INDEX_COUNT; index++)
            if (displayInitByte(index) !== NOP) mismatches++;
        check(mismatches == 0, "indexes past the list return NOP (E3)");

        reportResults("tb_outputFPGA_pkg");
        $stop;
    end
endmodule
