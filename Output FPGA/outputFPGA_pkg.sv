//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/10/2026
//Purpose: Constants and mapping functions shared by every
//         Output FPGA module: clock and delays, image geometry,
//         SH1107 commands, the MCU protocol, and the RAM/display
//         pixel mapping.

package outputFPGA_pkg;
	//Clock and delays
	localparam CLK_HZ                  = 24_000_000; //HSOSC 48 MHz / 2
	localparam RESET_LOW_CYCLES        = CLK_HZ / 1000; //OLED RST held low for 1 ms
	localparam RESET_WAIT_CYCLES       = CLK_HZ / 1000; //wait 1 ms after RST goes high
	localparam DISPLAY_ON_WAIT_CYCLES  = CLK_HZ / 10;   //SH1107 needs 100 ms after display on
	localparam DELAY_WIDTH             = $clog2(DISPLAY_ON_WAIT_CYCLES + 1); //one counter for all three delays

	//Image storage info
	localparam NUM_IMAGES              = 64;
	localparam NUM_IMAGES_WIDTH        = 6;
	localparam NUM_COLS                = 128;
	localparam NUM_COLS_WIDTH          = 7;
	localparam NUM_PAGES               = 16;
	localparam NUM_PAGES_WIDTH         = 4;
	localparam ROWS_PER_PAGE           = 8;
	localparam WORD_WIDTH              = 16;
	localparam WORDS_PER_COL           = 8;
	localparam WORDS_PER_COL_WIDTH     = 3;
	localparam OVERALL_ADDRESS_WIDTH	= 16;
	localparam SPRAM_ADDRESS_WIDTH	    = 14;
	localparam SPRAM_BLOCKS            = 4;
	localparam SPRAM_BLOCKS_WIDTH      = 2;
	localparam BYTE_WIDTH              = 8;

	//Each page is a 3 byte header (set page, column low, column high) then one byte per column
	localparam PAGE_HEADER_BYTES       = 3;
	localparam PAGE_BYTES              = PAGE_HEADER_BYTES + NUM_COLS;
	localparam PAGE_BYTES_WIDTH        = $clog2(PAGE_BYTES);

	//SH1107 commands
	localparam CMD_SET_PAGE 		= 8'hB0;
	localparam CMD_COLUMN_LOW 		= 8'h00;
	localparam CMD_COLUMN_HIGH		= 8'h10;
	localparam CMD_DISPLAY_ON 		= 8'hAF;
	localparam INIT_LENGTH 			= 22;
	localparam INIT_LENGTH_WIDTH	= 5;

	function automatic logic[BYTE_WIDTH-1:0] displayInitByte (
		input logic[INIT_LENGTH_WIDTH-1:0] index
		);
		case (index)
			0:  displayInitByte = 8'hAE; // display off
			1:  displayInitByte = 8'hD5; // clock divide / osc freq
			2:  displayInitByte = 8'h50;
			3:  displayInitByte = 8'h20; // memory addressing mode
			4:  displayInitByte = 8'h81; // contrast
			5:  displayInitByte = 8'h4F;
			6:  displayInitByte = 8'hAD; // DC-DC control
			7:  displayInitByte = 8'h8A;
			8:  displayInitByte = 8'hA0; // segment remap
			9:  displayInitByte = 8'hC0; // COM scan direction
			10: displayInitByte = 8'hDC; // display start line
			11: displayInitByte = 8'h00;
			12: displayInitByte = 8'hD3; // display offset
			13: displayInitByte = 8'h00; // 0: the Adafruit 128x128 board needs no offset (60 shifted the image 32 columns)
			14: displayInitByte = 8'hD9; // pre-charge period
			15: displayInitByte = 8'h22;
			16: displayInitByte = 8'hDB; // VCOMH deselect level
			17: displayInitByte = 8'h35;
			18: displayInitByte = 8'hA8; // multiplex ratio
			19: displayInitByte = 8'h7F;
			20: displayInitByte = 8'hA4; // output follows RAM
			21: displayInitByte = 8'hA6; // normal (non-inverted)
			default: displayInitByte = 8'hE3; // NOP
		endcase
	endfunction

	//Display SPI Params
	localparam DISPLAY_DATA_WIDTH			= 8;
    localparam DISPLAY_DATA_WIDTH_WIDTH		= 4;
	localparam DISPLAY_SCLK_COUNTER			= 3;
    localparam DISPLAY_SCLK_COUNTER_WIDTH	= 2;

	//MCU protocol. Keep in sync with MCU/fpgaLink.h
	//Codes are written first bit on the wire on the left.
	localparam CODE_WIDTH              = 2;
	localparam CODE_SET_LEDS           = 2'b00; //then LED_COUNT LED bits
	localparam CODE_SELECT_IMAGE       = 2'b10; //then a NUM_IMAGES_WIDTH image index
	localparam CODE_STORE_IMAGE        = 2'b01; //then a NUM_IMAGES_WIDTH image index and WORDS_PER_IMAGE words
	localparam CODE_UNDEFINED          = 2'b11; //ignored until CS goes high
	localparam LED_COUNT               = 3;
	localparam WORDS_PER_IMAGE         = NUM_COLS * WORDS_PER_COL;
	localparam WORD_INDEX_WIDTH        = $clog2(WORDS_PER_IMAGE); //{image, wordIndex} is the RAM address
	localparam WORD_BIT_COUNT_WIDTH    = $clog2(WORD_WIDTH);

	//Memory Mapping Functions

	localparam logic [3:0] WRITE_ALL_NIBBLES = 4'b1111;

	function automatic logic[OVERALL_ADDRESS_WIDTH-1:0] ramAddress(
		input logic[NUM_IMAGES_WIDTH-1:0]	image,
		input logic[NUM_COLS_WIDTH-1:0]		column,
		input logic[NUM_PAGES_WIDTH-1:0]	page
	);
		ramAddress = {image, column, page[NUM_PAGES_WIDTH-1:1]};
	endfunction

	function automatic logic[ROWS_PER_PAGE-1:0] displayByte(
		input logic[WORD_WIDTH-1:0]	word,
		input logic			pageIsOdd
	);
		for(int i = 0; i < ROWS_PER_PAGE; ++i)
			if(pageIsOdd) displayByte[i] = word[ROWS_PER_PAGE-1-i];
			else displayByte[i] = word[WORD_WIDTH-1-i];
	endfunction

endpackage
