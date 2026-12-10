//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/10/2026
//Purpose: Brings up the SH1107 OLED (reset pulse, init list,
//         one blank frame, display on, 100 ms wait) and then
//         sends the selected image from imageRam forever.
//         Picks each byte and its D/C value; spiMaster does the SPI.

module displayOut
	import outputFPGA_pkg::BYTE_WIDTH;
	import outputFPGA_pkg::CMD_COLUMN_HIGH;
	import outputFPGA_pkg::CMD_COLUMN_LOW;
	import outputFPGA_pkg::CMD_DISPLAY_ON;
	import outputFPGA_pkg::CMD_SET_PAGE;
	import outputFPGA_pkg::DELAY_WIDTH;
	import outputFPGA_pkg::DISPLAY_DATA_WIDTH;
	import outputFPGA_pkg::DISPLAY_DATA_WIDTH_WIDTH;
	import outputFPGA_pkg::DISPLAY_SCLK_COUNTER;
	import outputFPGA_pkg::DISPLAY_SCLK_COUNTER_WIDTH;
	import outputFPGA_pkg::INIT_LENGTH;
	import outputFPGA_pkg::INIT_LENGTH_WIDTH;
	import outputFPGA_pkg::NUM_COLS_WIDTH;
	import outputFPGA_pkg::NUM_IMAGES_WIDTH;
	import outputFPGA_pkg::NUM_PAGES;
	import outputFPGA_pkg::NUM_PAGES_WIDTH;
	import outputFPGA_pkg::OVERALL_ADDRESS_WIDTH;
	import outputFPGA_pkg::PAGE_BYTES;
	import outputFPGA_pkg::PAGE_BYTES_WIDTH;
	import outputFPGA_pkg::PAGE_HEADER_BYTES;
	import outputFPGA_pkg::WORD_WIDTH;
	import outputFPGA_pkg::displayByte;
	import outputFPGA_pkg::displayInitByte;
	import outputFPGA_pkg::ramAddress;
#(
	//for testbenches
	parameter RESET_LOW_CYCLES       = outputFPGA_pkg::RESET_LOW_CYCLES,
	parameter RESET_WAIT_CYCLES      = outputFPGA_pkg::RESET_WAIT_CYCLES,
	parameter DISPLAY_ON_WAIT_CYCLES = outputFPGA_pkg::DISPLAY_ON_WAIT_CYCLES
)(
	input  logic clk,
	input  logic reset,
	input  logic [NUM_IMAGES_WIDTH-1:0] selectedImage,
	input  logic imageSelected,
	output logic readRequest,
	output logic [OVERALL_ADDRESS_WIDTH-1:0] readAddress,
	input  logic readValid,
	input  logic [WORD_WIDTH-1:0] readData,
	output logic oledSclk,
	output logic oledMosi,
	output logic oledCsN,
	output logic oledDc,
	output logic oledRstN
);
	//Position of each header byte within a page
	localparam SET_PAGE_BYTE   = 0;
	localparam COLUMN_LOW_BYTE = 1;
	localparam BLANK_BYTE      = 8'h00; //all pixels off

	typedef enum logic [2:0] {RESET_LOW = 3'b000, RESET_WAIT = 3'b001, INIT = 3'b010, CLEAR = 3'b011,
	                          DISPLAY_ON = 3'b100, WAIT_ON = 3'b101, FRAME = 3'b110} statetype;
	statetype state, nextstate;

	logic [DELAY_WIDTH-1:0] delayCount;
	logic [INIT_LENGTH_WIDTH-1:0] initIndex;
	logic [NUM_PAGES_WIDTH-1:0] page;
	logic [PAGE_BYTES_WIDTH-1:0] pageByte;
	logic [NUM_COLS_WIDTH-1:0] column;
	logic [NUM_IMAGES_WIDTH-1:0] displayImage;
	logic blank;
	logic [BYTE_WIDTH-1:0] byteToSend;
	logic byteIsData, byteReady, spiLoad;

	logic delayDone, lastInitByte, lastPageByte, lastFrameByte, sendsBytes;
	assign delayDone     = (delayCount == 0);
	assign lastInitByte  = (initIndex == INIT_LENGTH-1);
	assign lastPageByte  = (pageByte == PAGE_BYTES-1);
	assign lastFrameByte = lastPageByte && (page == NUM_PAGES-1);
	assign sendsBytes    = (state == INIT) || (state == CLEAR) || (state == DISPLAY_ON) || (state == FRAME);
	assign column        = NUM_COLS_WIDTH'(pageByte - PAGE_HEADER_BYTES);
	assign readAddress   = ramAddress(displayImage, column, page);

	//spiLoad pulses for one clk when spiMaster has captured byteToSend, so every
	//"a byte was sent" step below happens on spiLoad
	always_comb
		case (state)
			RESET_LOW:  nextstate = delayDone ? RESET_WAIT : RESET_LOW;
			RESET_WAIT: nextstate = delayDone ? INIT : RESET_WAIT;
			INIT:       nextstate = (spiLoad && lastInitByte) ? CLEAR : INIT;
			CLEAR:      nextstate = (spiLoad && lastFrameByte) ? DISPLAY_ON : CLEAR;
			DISPLAY_ON: nextstate = spiLoad ? WAIT_ON : DISPLAY_ON;
			WAIT_ON:    nextstate = delayDone ? FRAME : WAIT_ON;
			FRAME:      nextstate = FRAME;
			default:    nextstate = RESET_LOW;
		endcase

	//Delays and the OLED reset pin
	always_ff @(posedge clk, negedge reset)
		if (!reset) begin
			state <= RESET_LOW;
			delayCount <= DELAY_WIDTH'(RESET_LOW_CYCLES - 1);
			oledRstN <= 1'b0; //OLED reset starts low
		end else begin
			if (state == RESET_LOW && delayDone) begin
				delayCount <= DELAY_WIDTH'(RESET_WAIT_CYCLES - 1);
				oledRstN <= 1'b1;
			end else if (state == DISPLAY_ON && spiLoad) delayCount <= DELAY_WIDTH'(DISPLAY_ON_WAIT_CYCLES - 1);
			else if (!delayDone) delayCount <= delayCount - 1;
			state <= nextstate;
		end

	//Where we are in the init list and the frame. Advances once per sent byte.
	always_ff @(posedge clk, negedge reset)
		if (!reset) begin
			initIndex <= '0;
			page <= '0;
			pageByte <= '0;
			displayImage <= '0;
			blank <= 1'b1;
		end else begin
			if (spiLoad && state == INIT) begin
				if (lastInitByte) begin //the CLEAR frame is a normal frame with every pixel blank
					page <= '0;
					pageByte <= '0;
					blank <= 1'b1;
				end else initIndex <= initIndex + 1;
			end else if (spiLoad && (state == CLEAR || state == FRAME)) begin
				if (lastPageByte) begin
					pageByte <= '0;
					page <= page + 1; //wraps to page 0 after the last page
				end else pageByte <= pageByte + 1;
			end
			//Only take a new image at the start of a frame, so a frame never mixes two images
			if ((state == WAIT_ON && delayDone) || (state == FRAME && spiLoad && lastFrameByte)) begin
				displayImage <= selectedImage;
				blank <= !imageSelected;
			end
		end

	//Prepare the next byte while the last one is still shifting out, and hand it to spiMaster
	always_ff @(posedge clk, negedge reset)
		if (!reset) begin
			byteToSend <= '0;
			byteIsData <= 1'b0;
			byteReady <= 1'b0;
			readRequest <= 1'b0;
			oledDc <= 1'b0;
		end else begin
			if (spiLoad) begin
				byteReady <= 1'b0;
				oledDc <= byteIsData; //D/C changes only once the byte it belongs to is captured
			end else if (sendsBytes && !byteReady) begin
				if (state == INIT) begin
					byteToSend <= displayInitByte(initIndex);
					byteIsData <= 1'b0;
					byteReady <= 1'b1;
				end else if (state == DISPLAY_ON) begin
					byteToSend <= CMD_DISPLAY_ON;
					byteIsData <= 1'b0;
					byteReady <= 1'b1;
				end else if (pageByte < PAGE_HEADER_BYTES) begin //page header, always starting at column 0
					if (pageByte == SET_PAGE_BYTE) byteToSend <= CMD_SET_PAGE | page;
					else if (pageByte == COLUMN_LOW_BYTE) byteToSend <= CMD_COLUMN_LOW;
					else byteToSend <= CMD_COLUMN_HIGH;
					byteIsData <= 1'b0;
					byteReady <= 1'b1;
				end else if (blank) begin
					byteToSend <= BLANK_BYTE;
					byteIsData <= 1'b1;
					byteReady <= 1'b1;
				end else if (readRequest && readValid) begin //pixel byte: hold readRequest until the RAM answers
					byteToSend <= displayByte(readData, page[0]);
					byteIsData <= 1'b1;
					byteReady <= 1'b1;
					readRequest <= 1'b0;
				end else readRequest <= 1'b1;
			end
		end

	spiMaster #(
		.DATAWIDTH(DISPLAY_DATA_WIDTH),
		.DATAWIDTHWIDTH(DISPLAY_DATA_WIDTH_WIDTH),
		.SCLKCOUNTER(DISPLAY_SCLK_COUNTER),
		.SCLKCOUNTERWIDTH(DISPLAY_SCLK_COUNTER_WIDTH)
	) displaySpi(
		.clk(clk),
		.reset(reset),
		.data(byteToSend),
		.spiFlag(byteReady),
		.spiLoad(spiLoad),
		.sclk(oledSclk),
		.ce(oledCsN),
		.mosi(oledMosi)
	);

endmodule
