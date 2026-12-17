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

## Usage

## Architecture

The system consists of a controller board and multiple worker boards. 

The controller (master) board manages job distribution and creation, coordinates communication with the worker baords, and collects computation results. It divides matrix multiplications into mac operations. 

The worker boards recieve assigned blocks, perform the corresponding MAC operations with their dual cores, and return their results to the controller. Each worker uses its RP2350 processor to perform computations independently of the other boards.

The architecture is designed to support parallel execution across both processing cores and multiple boards. 

## Subsystem Implementations

## Reliability

As the computation is distributed across multiple boards, there are several ways we incorporate system reliability

- A CRC when reading and writing to the SD Card
- Dedicated ready signals which prevent the master from initiating transfers before a worker is prepared. 
- Independent worker states allow the scheduler to track each workers state separely and manage concurrent jobs. This also allows the system to work even on just one worker pico. 


## Challenges

## AI Usage

Researching Pico functions, understanding code, brainstorming approaches
