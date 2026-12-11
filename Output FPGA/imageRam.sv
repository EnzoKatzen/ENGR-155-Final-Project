//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/4/2026
//Purpose: Stores and retrieves 64 images in SPRAM

module imageRam
	import outputFPGA_pkg::OVERALL_ADDRESS_WIDTH;
	import outputFPGA_pkg::SPRAM_ADDRESS_WIDTH;
	import outputFPGA_pkg::SPRAM_BLOCKS;
	import outputFPGA_pkg::SPRAM_BLOCKS_WIDTH;
	import outputFPGA_pkg::WORD_WIDTH;
	import outputFPGA_pkg::WRITE_ALL_NIBBLES;
(
	input logic reset,
	input logic clk,
	input logic writeEnable,
	input logic [OVERALL_ADDRESS_WIDTH-1:0] writeAddress,
	input logic [WORD_WIDTH-1:0] writeData,
	input logic readRequest,
	input logic [OVERALL_ADDRESS_WIDTH-1:0] readAddress,
	output logic readValid,
	output logic [WORD_WIDTH-1:0] readData
);

	logic doWrite, doRead;
	logic [OVERALL_ADDRESS_WIDTH-1:0] address;

	assign doWrite = writeEnable;
	assign doRead = readRequest && !writeEnable && !readValid;

	assign address = doWrite ? writeAddress : readAddress;

	logic [SPRAM_BLOCKS_WIDTH-1:0] blockSelect, readBlock;
	logic [SPRAM_ADDRESS_WIDTH-1:0] blockAddress;

	assign blockSelect = address[OVERALL_ADDRESS_WIDTH-1 -: SPRAM_BLOCKS_WIDTH];
	assign blockAddress = address[SPRAM_ADDRESS_WIDTH-1:0];

	logic [WORD_WIDTH-1:0] blockData [SPRAM_BLOCKS];
	//Using generate to save effort.
	//Because of that, there are SPRAM_BLOCKS of RAM, so I have to make an array to keep track.
	genvar block;
	generate for (block = 0; block < SPRAM_BLOCKS; block++) begin : spramBlocks
		SP256K imageblk(
			.AD(blockAddress),
			.DI(writeData),
			.WE(doWrite),
			.CS((doWrite || doRead) && (blockSelect == block)),
			.MASKWE(WRITE_ALL_NIBBLES),
			.CK(clk),
			//Power pins must be driven: synthesis ties unconnected inputs low, and PWROFF_N = 0 powers the RAM off
			.STDBY(1'b0),
			.SLEEP(1'b0),
			.PWROFF_N(1'b1),
			.DO(blockData[block])
		);
	end
	endgenerate

	always_ff @(posedge clk, negedge reset) begin
		if (!reset) begin
			readValid <= 1'b0;
			readBlock <= '0;
		end else begin
			readValid <= doRead;
			if(doRead) readBlock <= blockSelect;
		end
	end

	//Output the read block
	assign readData = blockData[readBlock];

endmodule
