# PUDA: Pico Unified Device Architecture

## Overview

This project aims to implement multicore and multi board parallelization for matrix operations. Users can publish a target matrix and run matrix multiplication across parallel devices and cores. Currently, the current implementation uses Multiply - Accumelate (MAC) operations, which forms the basis of matrix multiplication.

The project was divided by between us with the aim of isolating subsystems. Connor worked on the SPI interface to talk to an SD card reader. Aaditya worked on writing the multicore operations. Joseph worked on the master scheduler and inter-board communications prototols.

### File Structure
``` c
├── CMakeLists.txt // cmake compiler linker and definitions
├── CMakePresets.json // cmake cli presets
├── pico.env // target environment variables
├── pico_sdk_import.cmake // locate SDK
src
    ├── common
    │   ├── bus_config.h // pin configs
    │   ├── mac_block.h //struct that holds matrix-accumulate blocks
    │   ├── nibble_bus.c //
    │   ├── nibble_bus.h //
    │   ├── nibble_bus.pio //pio assembly for master-worker comms 
    │   └── worker_job.h //struct that is sent to worker picos
    ├── master
    │   ├── CMakeLists.txt //master build config file
    │   ├── core1.c //utility funcs to send and recieve across cores
    │   ├── core1.h // global func defs for core1
    │   ├── main.c // initilizes and runs the scheduler to process a matrix multiplication
    │   ├── master_bus.c // implements logic to send and recieve data from compute picos
    │   ├── master_bus.h //global func defs for master_bus
    │   ├── scheduler.c //coordinates sending jobs to different compute picos as they become available
    │   ├── scheduler.h //global func defs for scheduler
    │   ├── worker_comm.c // wrapper for master_bus, was originally trying to put interrupt logic here
    │   └── worker_comm.h //global func defs for worker_comm
    └── worker
        ├── CMakeLists.txt // worker build config file
        ├── compute.c // implements the mac operation
        ├── compute.h //glocal func defs for comput
        ├── main.c //handles recieving data and sending dot product
        ├── worker_bus.c // communicates with the master pico
        └── worker_bus.h //global func defs for worker_bus



```

## Setup
- Connect all the Picos power and ground to a shared 3v3 and GND respectively 
- Connect the SD card on Pins 6-9 (as defined in)
- Connect 1-3 worker Picos to the following pins (as defined in src/common/bus_config.h)
Note that the data wires consist of the base and the 3 PIN values above it, such that each worker pico takes up 6 consecutive pins on the master pico 

``` c
//master-side connectiosn
#define WORKER1_DATA_BASE 10
#define WORKER1_CLOCK 14
#define WORKER1_READY 15

#define WORKER2_DATA_BASE 16
#define WORKER2_CLOCK 20
#define WORKER2_READY 21

#define WORKER3_DATA_BASE 0
#define WORKER3_CLOCK 4
#define WORKER3_READY 5

//worker-side conenctions - same for all workers
#define WORKER_DATA_BASE 10
#define WORKER_CLOCK 14
#define WORKER_READY 15
```
- Use the following commands in the puda home directory to build and flash this project. Connect each pico to the laptop and 

``` c
// only need to run once, regardless of whether you are flashing to master / worker
cmake -S . -B build
cmake --build build


// Use the command to flash to either master or pico
picotool load -f build/src/master/master.uf2 //flashes master uf2 to the connected pico
picotool load -f build/src/worker/worker.uf2 //flashes worker uf2 to the connected pico 

//Allows you to monitor telem & output,
sudo picocom -b 115200 /dev/ttyACM0 //allows for viewing of the output by monitoring the terminal 
```

## Architecture

![PUDA architecture](assets/architecture.png)

The system consists of a controller board and multiple worker boards. 

The controller (master) board manages job distribution and creation, coordinates communication with the worker baords, and collects computation results. It divides matrix multiplications into mac operations. 

The worker boards recieve assigned blocks, perform the corresponding MAC operations with their dual cores, and return their results to the controller. Each worker uses its RP2350 processor to perform computations independently of the other boards.

The architecture is designed to support parallel execution across both processing cores and multiple boards. 

## Subsystem Implementations

### Multicore Operations
The multicore subsystem uses the RP2350's second core to parallelize MAC operations. Each worker contains the main logic in core 0, and implements a queue which transfers processing jobs and fuctions to the second core. The results are sent across a second queue.

Queue implementation:
- `core1_init()` creates a job queue and a result queue and launches Core 1.
- `core1_job_fn` is defines the struct for a queue context object to Core 1. A job takes one pointer to the `core1_job_fn` and returns a 64-bit result.
- core1_submit(function, arg) adds a function to the Core 1 job queue.
- Result collection: core1_collect(result, timeout_ms) waits for a job to finish. It then writes its result to the provided pointer which is defiend before. 

Computation implementation(compute_mac_block() ):
1. The 64-pair block is divided into 2 halves inside the core, lower half and an upper half.
2. The upper block is published to the Core 1 queue.
3. cores compute in paralell.
4. Core 0 collects Core 1's partial sum and adds it to its own. The total is sent back over the bus

### DSP Assembly
The multiply accumulate is written in ARM assembly (src/worker/mac_dsp.s) and called from C as:

``` c
int64_t mac_dsp(const int16_t *a, const int16_t *b, uint32_t count);
```

The arm code uses SMLALD, which is an instruction from M33's DSP core. One SMLALD multiplies two words of signed 16-bit values and adds both products to a resultant 64-bit sum. Each pass loops through two 16 bit values in paralell so it processes two MACs per pass:

``` asm
1:  ldr     r4, [r0], #4        
    ldr     r5, [r1], #4
	smlald  r3, r12, r4, r5
	subs    r2, #2
    bne     1b
```

- a, b and count are defined by the c function in r0, r1 and r2. The result is summed across r3 (low word) and r12 (high word) as its a 64 bit word and returned in r0 and r1. r4 and r5 are allocated to handle scratch operations, are restored as previous state since arm mandates it.
- SMLALD consumes elements in pairs as it processes 2 registers at a time, therefore count must be even and non-zero. `mac_range()` implements a check and calls mac_c() which is a plain C loop as a fallback.
- `mac_dsp.s` is listed in `src/worker/CMakeLists.txt.`
- The assembly loop is 5 instructions per two elements in comparison, the C loop compiles to 11 instructions per element.

### Master-Worker Communications
Each worker Pico communicates with the master through a 4-bit data bus, a shared clock signal generated by the master, and a dedicated READY signal.
The use of this custom parallel interface was intended to provide a performance advantage over conventional communication protocols such as UART, I2C, and SPI. Rather than relying on serialized data transmission and the associated protocol overhead, the 4-bit bus transfers multiple bits simultaneously on each clock cycle. The master controls the clock directly, allowing transfers to operate at a predictable, configurable rate without additional handshaking or addressing overhead. Combined with PIO and DMA, data reception and transmission can be handled largely by dedicated hardware rather than requiring continuous CPU intervention. This reduces communication overhead and allows the processors to spend more time executing computational workloads.

1. Master sends a job to the worker:
   - The worker enters its idle state and asserts its READY signal to indicate that it is available to receive data.
   - The master polls for the READY signal and transmits the job data over the 4-bit data bus, sending one nibble per clock cycle.
   - The worker's PIO state machine receives the incoming nibbles.
   - DMA transfers the received data into the worker's memory.
   - Once the complete data block has been received, the worker deasserts READY and begins computation.
   - Worker returns the result
   - After completing its computation, the worker asserts READY again to indicate that its result is available.
2. The master detects READY and initiates a read transaction.
   - The master generates clock pulses and samples the 4-bit data bus, receiving one nibble per clock cycle.
   - The received nibbles are transferred into the master's memory through DMA.
   - Once the complete result has been received, the master releases the communication interface, and the worker can accept another job.

### Scheduler
The scheduler keeps track of each worker pico in a fsm with 5 states:

- WORKER_IDLE: Worker is available and signals READY. The scheduler can assign it a job.
- WORKER_SENDING: Master is transmitting the input data block to the worker.
- WORKER_BUSY: Worker is using its dual cores to compute its assigned job.
- WORKER_RECEIVING_RESULT: Master is receiving the worker's computed result.
- WORKER_WAITING_FOR_READY: Result has been collected; scheduler waits for the worker to return to its ready condition.

The scheduler continuously iterates over the workers and services each one's current state. Since every worker has its own state, the scheduler can dispatch a new job to an available worker while other workers are still computing or returning results. This approach avoids waiting for one worker to finish before assigning work to another. It also allows the master to keep track of job assignments, collect completed results, and update the corresponding output matrix elements. It also is responsible for breaking up the matrix into jobs for the worker picos.

### SD Card

## Reliability

As the computation is distributed across multiple boards, there are several ways we incorporate system reliability

- A CRC when reading and writing to the SD Card
- Dedicated ready signals which prevent the master from initiating transfers before a worker is prepared. 
- Independent worker states allow the scheduler to track each workers state separely and manage concurrent jobs. This also allows the system to work even on just one worker pico. 

## AI Usage

Joseph

Researching Pico functions, understanding code, brainstorming approaches

Aaditya
Understanding how DSP core works. Debugging assembly. Setting up tool chain and repo structure. Learning Cmake. General random debugging errors. Searching through datasheet / documentation when cmd-f wasnt enough.
