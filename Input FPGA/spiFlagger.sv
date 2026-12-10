//Author: Enzo Katzen - ekatzen@hmc.edu
//Date: 11/17/2026
//Purpose: sets a flag when values have changed
//         so they can send via SPI. Also resends unchanged values
//         after RESENDCHECKS checks with no send, so the MCU gets a
//         full copy at startup and recovers from a lost message.

module spiFlagger #(
	parameter WIDTH = 18,
	parameter COUNTERWIDTH = 16,
	parameter COUNTERMAX = 16'd47999,
	parameter RESENDCHECKS = 100, //checks in a row with no send before resending anyway
    parameter RESENDCHECKSWIDTH = 7
)(
	input  logic clk,
    input  logic reset,
	input  logic [COUNTERWIDTH-1:0] counter,
	input  logic [WIDTH-1:0] sin,
	output logic [WIDTH-1:0] sold,
    output logic             spiFlag,
    input  logic             spiLoad
);
    logic spiLoadOld;
    logic [RESENDCHECKSWIDTH-1:0] quietChecks; //checks since the last send
	always_ff @ (posedge clk, negedge reset) begin
        if(!reset) begin 
            spiFlag <= 1'b0;
            spiLoadOld <= 1'b0;
            sold <= 'b0;
            quietChecks <= '0;
        end else begin
            if (spiLoad && !spiLoadOld) begin //if spiLoad is high, but spiLoadOld is not, then it is the rising edge of spiLoad
                spiFlag <= 1'b0; //so SPI just started. Drop the flag to run SPI.
            end
            if(counter == COUNTERMAX) begin
                //send if sin is different than sold (it has changed), or if nothing was sent for RESENDCHECKS checks
                if(sin != sold || quietChecks == RESENDCHECKS-1) begin
                    spiFlag <= 1'b1; //so raise the flag
                    sold <= sin;     //and set sold to the current sin.
                    quietChecks <= '0;
                end else begin
                    quietChecks <= quietChecks + 1;
                end
            end
            spiLoadOld <= spiLoad;
        end
    end
    
endmodule
