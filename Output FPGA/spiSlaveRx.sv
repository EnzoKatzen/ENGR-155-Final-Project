//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 12/10/2026
//Purpose: Receives SPI (mode 0, MCU is master) by oversampling
//         SCK, MOSI and CS with clk, so there is only one clock
//         domain. Gives one-clk pulses per bit and per message start.
//         MCU SCK must be at most clk / 8 (3 MHz at 24 MHz).

module spiSlaveRx(
	input  logic clk,
	input  logic reset,
	input  logic mcuSck,
	input  logic mcuMosi,
	input  logic mcuCsN,
	output logic bitValid,
	output logic bitValue,
	output logic messageStart,
	output logic messageActive
);

	//CS is inverted before syncing so the synchronizer's reset value (0) means "no message"
	logic [2:0] syncedPins;
	logic sckSynced, mosiSynced, csActiveSynced;
	twoFlopSynchronizer #(.WIDTH(3)) mcuPinSynchronizer(
		.clk(clk),
		.reset(reset),
		.inputs({mcuSck, mcuMosi, ~mcuCsN}),
		.syncedInputs(syncedPins)
	);
	assign {sckSynced, mosiSynced, csActiveSynced} = syncedPins;

	//Edges are found by comparing with last clk's synced value
	logic sckPrevious, csActivePrevious;
	always_ff @(posedge clk, negedge reset)
		if (!reset) begin
			sckPrevious <= 1'b0;
			csActivePrevious <= 1'b0;
			bitValid <= 1'b0;
			bitValue <= 1'b0;
			messageStart <= 1'b0;
		end else begin
			sckPrevious <= sckSynced;
			csActivePrevious <= csActiveSynced;
			bitValid <= sckSynced && !sckPrevious && csActiveSynced;
			bitValue <= mosiSynced;
			messageStart <= csActiveSynced && !csActivePrevious;
		end

	assign messageActive = csActiveSynced;

endmodule
