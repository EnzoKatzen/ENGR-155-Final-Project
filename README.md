This repo contains the C and System Verilog files for our team's E155 final project to create a hardware equivalent of the game "Keep Talking and Nobody Explodes".
The hardware implementation includes an FPGA for debouncing inputs, an FPGA for powering output displays, and an MCU for running game logic and interacting with
additional hardware including an accelerometer and a character display. The input FPGA folder contains all files used for the debouncing FPGA including both
module for debouncing, modules for determining when there is a change in the inputs, and a module to use the SPI IP to communicate changes with the MCU. The output
FPGA folder contains all files used for the display FPGA including the SPI IP module for communicating with the MCU and the modules for the OLEG display it powers.
The MCU folder contains all the files for the MCU including the game logic, relevant peripherals files, header files, etc. 
