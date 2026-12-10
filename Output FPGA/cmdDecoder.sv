//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/10/2026
//Purpose: Parses the MCU's messages from spiSlaveRx's bits:
//         set LEDs, select the displayed image, or store an
//         image into imageRam. Every CS fall restarts parsing,
//         and bits after the end of a message are ignored.

module cmdDecoder
	import outputFPGA_pkg::CODE_SELECT_IMAGE;
	import outputFPGA_pkg::CODE_SET_LEDS;
	import outputFPGA_pkg::CODE_STORE_IMAGE;
	import outputFPGA_pkg::CODE_WIDTH;
	import outputFPGA_pkg::LED_COUNT;
	import outputFPGA_pkg::NUM_IMAGES_WIDTH;
	import outputFPGA_pkg::OVERALL_ADDRESS_WIDTH;
	import outputFPGA_pkg::WORD_BIT_COUNT_WIDTH;
	import outputFPGA_pkg::WORD_INDEX_WIDTH;
	import outputFPGA_pkg::WORD_WIDTH;
	import outputFPGA_pkg::WORDS_PER_IMAGE;
(
	input  logic clk,
	input  logic reset,
	input  logic bitValid,
	input  logic bitValue,
	input  logic messageStart,
	output logic [LED_COUNT-1:0] ledState,
	output logic [NUM_IMAGES_WIDTH-1:0] selectedImage,
	output logic imageSelected,
	output logic writeEnable,
	output logic [OVERALL_ADDRESS_WIDTH-1:0] writeAddress,
	output logic [WORD_WIDTH-1:0] writeData
);
	typedef enum logic [2:0] {READ_CODE = 3'b000, READ_LEDS = 3'b001, READ_SELECT = 3'b010,
	                          READ_STORE_INDEX = 3'b011, READ_STORE_DATA = 3'b100, IGNORE = 3'b101} statetype;
	statetype state, nextstate;

	logic [WORD_WIDTH-1:0] shiftIn, nextShift;
	logic [WORD_BIT_COUNT_WIDTH-1:0] bitCount, fieldLastBit;
	logic [NUM_IMAGES_WIDTH-1:0] storeImage;
	logic [WORD_INDEX_WIDTH-1:0] wordIndex;
	logic fieldDone;

	//Bits shift in from the right, so the first bit on the wire ends up as the MSB
	assign nextShift = {shiftIn[WORD_WIDTH-2:0], bitValue};

	//Each state reads a field of a different length
	always_comb
		case (state)
			READ_CODE:        fieldLastBit = WORD_BIT_COUNT_WIDTH'(CODE_WIDTH - 1);
			READ_LEDS:        fieldLastBit = WORD_BIT_COUNT_WIDTH'(LED_COUNT - 1);
			READ_STORE_DATA:  fieldLastBit = WORD_BIT_COUNT_WIDTH'(WORD_WIDTH - 1);
			default:          fieldLastBit = WORD_BIT_COUNT_WIDTH'(NUM_IMAGES_WIDTH - 1); //READ_SELECT, READ_STORE_INDEX
		endcase
	assign fieldDone = bitValid && (state != IGNORE) && (bitCount == fieldLastBit);

	always_comb
		if (messageStart) nextstate = READ_CODE; //a new message always restarts parsing, even mid-store
		else if (!fieldDone) nextstate = state;
		else case (state)
			READ_CODE:
				case (nextShift[CODE_WIDTH-1:0])
					CODE_SET_LEDS:     nextstate = READ_LEDS;
					CODE_SELECT_IMAGE: nextstate = READ_SELECT;
					CODE_STORE_IMAGE:  nextstate = READ_STORE_INDEX;
					default:           nextstate = IGNORE; //CODE_UNDEFINED
				endcase
			READ_STORE_INDEX: nextstate = READ_STORE_DATA;
			READ_STORE_DATA:  nextstate = (wordIndex == WORDS_PER_IMAGE-1) ? IGNORE : READ_STORE_DATA;
			default:          nextstate = IGNORE; //READ_LEDS, READ_SELECT: message done
		endcase

	always_ff @(posedge clk, negedge reset)
		if (!reset) begin
			state <= IGNORE; //nothing to parse until CS falls
			shiftIn <= '0;
			bitCount <= '0;
			storeImage <= '0;
			wordIndex <= '0;
			ledState <= '0; //all LEDs off
			selectedImage <= '0;
			imageSelected <= 1'b0;
			writeEnable <= 1'b0;
			writeAddress <= '0;
			writeData <= '0;
		end else begin
			state <= nextstate;
			writeEnable <= 1'b0; //one clk pulse per word; imageRam writes every clk it is high
			if (messageStart) bitCount <= '0;
			else if (bitValid && state != IGNORE) begin
				shiftIn <= nextShift;
				if (fieldDone) begin
					bitCount <= '0;
					case (state)
						READ_LEDS: ledState <= nextShift[LED_COUNT-1:0];
						READ_SELECT: begin
							selectedImage <= nextShift[NUM_IMAGES_WIDTH-1:0];
							imageSelected <= 1'b1; //stays set; the display is blank until the first select
						end
						READ_STORE_INDEX: begin
							storeImage <= nextShift[NUM_IMAGES_WIDTH-1:0];
							wordIndex <= '0;
						end
						READ_STORE_DATA: begin
							//Words arrive in RAM address order, so {image, wordIndex} is the address
							writeEnable <= 1'b1;
							writeAddress <= {storeImage, wordIndex};
							writeData <= nextShift;
							wordIndex <= wordIndex + 1;
						end
						default: ; //READ_CODE only picks the next state
					endcase
				end else bitCount <= bitCount + 1;
			end
		end

endmodule
