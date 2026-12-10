//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/10/2026
//Purpose: Top level module for display
//         and mistake output FPGA.

module outputFPGA_top
	import outputFPGA_pkg::LED_COUNT;
	import outputFPGA_pkg::NUM_IMAGES_WIDTH;
	import outputFPGA_pkg::OVERALL_ADDRESS_WIDTH;
	import outputFPGA_pkg::WORD_WIDTH;
#(
	//for testbenches
	parameter RESET_LOW_CYCLES       = outputFPGA_pkg::RESET_LOW_CYCLES,
	parameter RESET_WAIT_CYCLES      = outputFPGA_pkg::RESET_WAIT_CYCLES,
	parameter DISPLAY_ON_WAIT_CYCLES = outputFPGA_pkg::DISPLAY_ON_WAIT_CYCLES
)(
    input  logic reset, //from the MCU, active low; it pulses this at startup
    input  logic mcuSck,
    input  logic mcuMosi,
    input  logic mcuCsN,
    output logic oledSclk,
    output logic oledMosi,
    output logic oledCsN,
    output logic oledDc,
    output logic oledRstN,
    output logic [LED_COUNT-1:0] ledN
);
    logic clk;
    //Using template from iCE40 Oscillator Usage Guide
	HSOSC
	#(
		.CLKHF_DIV ("0b01") //Setting it to 24 MHz
	) OSCInst0 (
		.CLKHFPU(1'b1),
		.CLKHFEN(1'b1),
		.CLKHF(clk) //Setting clk to be the 24 MHz signal
	);


    logic bitValid, bitValue, messageStart;
    spiSlaveRx mcuLink(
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

    logic [LED_COUNT-1:0] ledState;
    logic [NUM_IMAGES_WIDTH-1:0] selectedImage;
    logic imageSelected, writeEnable;
    logic [OVERALL_ADDRESS_WIDTH-1:0] writeAddress;
    logic [WORD_WIDTH-1:0] writeData;
    cmdDecoder decoder(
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

    logic readRequest, readValid;
    logic [OVERALL_ADDRESS_WIDTH-1:0] readAddress;
    logic [WORD_WIDTH-1:0] readData;
    imageRam images(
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
        .RESET_LOW_CYCLES(RESET_LOW_CYCLES),
        .RESET_WAIT_CYCLES(RESET_WAIT_CYCLES),
        .DISPLAY_ON_WAIT_CYCLES(DISPLAY_ON_WAIT_CYCLES)
    ) display(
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

    assign ledN = ~ledState; //LEDs are active low: 1 in the message = LED on = pin low

endmodule
