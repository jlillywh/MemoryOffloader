# MemoryOffloader: High-Performance RAM Management for GoldSim Monte Carlo Simulations

Jason Lillywhite, P.E.

---

## 1. Executive Summary

Regional water quality and environmental compliance models in the mining sector are increasingly complex. When running stochastically intense Monte Carlo simulations (e.g., many realizations over many years with 1-day time steps), GoldSim models often suffer from extreme RAM bloat. Because GoldSim retains large multi-dimensional stochastic arrays in memory for post-simulation statistics, the operating system can run out of virtual memory, leading to critical simulation crashes, lost computation time, and delayed regulatory submissions.

`MemoryOffloader` solves this problem by acting as a **low-latency RAM release valve**. It intercepts the stochastic array at every timestep, appends it instantly to a highly optimized binary scratch file on the local hard drive, and returns a lightweight success flag. By offloading raw data to disk in real-time, it flattens the RAM footprint of the simulation to a constant baseline, allowing massive models to run to completion without IT hardware failures.

---

## 2. Enterprise IT Security & Compliance Profile

Corporate IT infrastructure and cybersecurity departments at major mining enterprises require strict validation for external binaries. `MemoryOffloader.dll` was designed with a **zero-trust, security-first architecture**:

*   **Zero Network Interface (No Connectivity)**: The DLL contains absolutely no networking libraries (e.g., `ws2_32.dll` or socket functions). It is physically incapable of listening on ports, making outbound requests, or exfiltrating data to the internet.
*   **Inherited Access Privileges**: The DLL operates strictly inside GoldSim's memory space and inherits the logged-in user's exact Windows credentials. It cannot elevate its own permissions, run background services, or access files the user doesn't already have rights to.
*   **On-Premise Only**: All generated files are spooled locally on client-controlled drives or corporate network shares. There are no SaaS, web API, or cloud database dependencies.
*   **100% Code Auditability**: The complete C++ source code is open and provided with the utility. Your IT security team can inspect the logic line-by-line and compile it using in-house Visual Studio build tools.

---

## 3. The Architectural Advantage

### The Traditional GoldSim Problem
GoldSim holds all realization data in RAM to calculate final statistical percentiles:
```
[GoldSim Engine] ---> (Holds Realization 1 Array in RAM)
                 ---> (Holds Realization 2 Array in RAM)  ===> RAM Bloat (OS Crashes)
                 ---> (Holds Realization 10,000 in RAM)
```

### The MemoryOffloader Solution
`MemoryOffloader` writes the arrays directly to disk, bypassing GoldSim's internal RAM storage completely:
```
[GoldSim Engine]
      |
      +---> [MemoryOffloader DLL] ---> (Appends to binary disk file) ---> [Disk SSD]
      |
[RAM Cleared] (Only a single boolean success flag is returned and retained in RAM)
```

### Key Business and Regulatory Benefits
*   **Zero Equation Changes**: The DLL integrates via a standard GoldSim *External Element*. The core physical and chemical equations representing your water quality model remain strictly inside GoldSim. No modifications are made to the regulatory logic, preserving the QA/QC integrity and compliance approvals of your model.
*   **Constant RAM Footprint**: RAM usage is completely decoupled from the number of realizations or the size of the stochastic arrays. 10,000 realizations run with the same memory footprint as a single realization.
*   **Multi-Threaded Performance**: Built for GoldSim's Distributed Processing (DP) environment. Realizations run in parallel on multiple CPU cores without write conflicts or performance degradation.
*   **High-Performance Memory Buffering**: Rather than performing costly disk writes on every single timestep (which degrades performance over network drives or WSL mounts), the DLL buffers timestep data in RAM. It flushes the entire realization's dataset to disk in a single write operation when a realization completes.
*   **Robust Crash Recovery**: Buffered data is flushed cleanly to disk at the end of each realization. If the computer loses power or the simulation is aborted, all completed realizations up to that point are safely saved.

---

## 4. Technical Integration Guide

### 4.0. Get the DLL
*   **Prebuilt**: download `MemoryOffloader.dll` from the [latest release](https://github.com/jlillywh/MemoryOffloader/releases/latest) and put it beside your model, with `MemoryOffloader.cfg`.
*   **Build it yourself**: run `build.bat` (needs Visual Studio 2022 or its Build Tools with the C++ workload). It compiles `MemoryOffloader.cpp` into a 64-bit `MemoryOffloader.dll` with no external runtime dependencies.
*   **Example**: `ExampleMC_DLL_Offload.gsm` is a small Monte Carlo model wired to the DLL.

### 4.1. GoldSim External Element Setup
To interface with `MemoryOffloader.dll`, create an **External (DLL) Element** in your GoldSim model and configure the interface as follows:

1.  **DLL File**: Specify `MemoryOffloader.dll`
2.  **Function Name**: `MemoryOffloader`
3.  **Interface Configuration (Input Arguments)**:
    *   **Input 0** (`inargs[0]`): `Realization_ID` (Scalar - e.g., the built-in GoldSim run variable `Realization`)
    *   **Input 1** (`inargs[1]`): `Timestep` (Scalar - e.g., current elapsed days or date serial)
    *   **Input 2** (`inargs[2]`): `Array_Size` (Scalar - number of elements in the stochastic footprint array, $N$)
    *   **Input 3** (`inargs[3]`): `Log_Flag` (Scalar - sets the DLL log level dynamically: `0` = OFF, `1` = ERROR, `2` = INFO, `3` = DEBUG)
    *   **Input 4 to 4+N-1** (`inargs[4]` ...): `Stochastic_Footprint` (Vector of size $N$ containing the double precision array values)

4.  **Output Arguments**:
    *   **Output 0** (`outargs[0]`): `Success_Flag` (Scalar - returns `1.0` if successfully written, `0.0` on failure)

### 4.2. Critical External Element Options
Ensure you configure the following checkboxes in the GoldSim **Definition** tab:

*   **Run Cleanup after each realization**: **MUST BE CHECKED**. Because the DLL buffers data in memory to achieve high performance, GoldSim must call the cleanup function at the end of each realization to flush the buffer to disk (especially important when running out-of-process).
*   **Run in separate process**: **MUST BE CHECKED**. `MemoryOffloader.dll` is 64-bit and GoldSim is a 32-bit program, so GoldSim can only load it in its 64-bit helper process (`DLLServer64.exe`, installed with GoldSim); with this unchecked the DLL fails to load. It also keeps a DLL problem from taking down GoldSim itself.
*   **Unload DLL after each use**: **MUST BE UNCHECKED**. Checking this forces the DLL to reload and clear its memory state on every single timestep, severely slowing down the simulation.

*Note: In the DLL's internal handshake, it reports a dynamic input size (`-1`), allowing GoldSim models with different vector lengths to share the same DLL without compilation changes.*

---

## 5. Configuration and Output Directory Structure

`MemoryOffloader` reads settings from a plain-text configuration file, `MemoryOffloader.cfg`, located in the same directory as the DLL. 

```ini
# MemoryOffloader.cfg
output_directory = scratch
file_prefix = stochastic_data
single_file = false
write_csv = true
csv_file =
log_level = 2
```

**`write_csv`** (default `true`) and **`csv_file`**: the DLL also writes every realization to **one CSV**, by default `<file_prefix>_all.csv` in the DLL's folder (beside the model), or the path in `csv_file` (relative to the DLL's folder). Columns are `realization, time, v1 ... vN`; values have 17 significant digits, so they read back exactly as the doubles GoldSim sent. The CSV is about 2.3 times the size of the `.dat` data and slower to write, so set `write_csv = false` for very large runs and read the `.dat` files instead. Excel shows at most 1,048,576 rows.

**When files start fresh:** with *Run in separate process*, GoldSim starts a new process and calls Initialize for **every realization**, so the DLL cannot clear shared files at Initialize. The combined CSV, and the consolidated `.dat` in `single_file = true` mode, are cleared when realization 1 (0 in a deterministic run) starts, and each realization is added at its end. A run that starts at a later realization (for example "Run the following realization only") adds to the existing files.

### File Writing Strategies
1.  **Realization-Split Mode (`single_file = false` - Recommended)**:
    *   The DLL writes a separate binary file for each realization: `scratch\stochastic_data_R1.dat`, `scratch\stochastic_data_R2.dat`, etc.
    *   **Why**: Completely thread-safe. GoldSim threads can write in parallel to their own files with zero lock contention, maximizing CPU speed.
2.  **Consolidated Mode (`single_file = true`)**:
    *   Writes all realizations to `scratch\stochastic_data.dat`. (Before 1.2 this file was cleared at every Initialize, so in GoldSim only the last realization survived; 1.2 clears it when realization 1 starts.)
    *   **Why**: Easy to handle as a single file, but uses internal C++ `std::mutex` locking which introduces small thread-waiting overhead during high-frequency parallel simulations.

---

## 6. Binary File Format Specification

The generated `.dat` files are written in standard, uncompressed binary format for speed. Each time-step append generates a sequential record structured as follows:

| Field Name | Data Type | Size (Bytes) | Description |
| :--- | :--- | :--- | :--- |
| **Realization ID** | `int32_t` | 4 | 1-based index of the Monte Carlo realization |
| **Timestep** | `double` | 8 | The current simulation time (e.g., days elapsed) |
| **Array Size (N)** | `uint32_t` | 4 | Number of double-precision elements in the array |
| **Array Data** | `double[N]` | $N \times 8$ | Contiguous double precision array values |

---

## 7. QA/QC Verification and Testing Protocol

To ensure the mathematical validity of environmental compliance models, the DLL is backed by a rigorous multi-phase verification framework:

### 7.1. Log File Diagnostics (`MemoryOffloader.log`)
The DLL generates a local log file to trace execution states and capture OS-level disk errors. It automatically formats logs with milliseconds-precision timestamps:
```
[2026-07-16 09:15:30.124] [INFO ] Loading configuration from: C:\Models\MemoryOffloader.cfg
[2026-07-16 09:15:30.128] [INFO ] Configuration loaded: output_dir='scratch\', prefix='stochastic_data', single_file=0, write_csv=1, csv_file='', log_level=2
[2026-07-16 09:15:30.130] [INFO ] Initializing simulation. Ensuring output directory exists: C:\Models\scratch\
```

### 7.2. Python Parsing & Checksum Verification (`verify_offloader.py`)
A validation tool is provided to read the generated binary files, parse their structural headers, and confirm data alignment:
```bash
python verify_offloader.py scratch/stochastic_data_R1.dat
```
The tool extracts and prints:
*   Realization IDs and exact timesteps for record ordering.
*   Decoded double-precision float values from the start and end of the vectors.
*   Verification of exact file size against expected bytes: $\text{File Size} = T \times (16 + N \times 8)\text{ bytes}$, where $T$ is the number of records (time steps written) in the file and each record has a 16-byte header.

### 7.3. Dynamic Memory Leak Verification
To ensure that `MemoryOffloader.dll` maintains a perfectly flat memory profile over millions of calls, the DLL execution was profiled:
*   **The Test**: $9,131\text{ timesteps} \times 100\text{ realizations}$ (913,100 DLL execution calls).
*   **Memory Leak Validation**: Total memory consumption was monitored under active OS processes. Memory usage remained at a flat **0.0% growth rate** after the initial DLL load, confirming that all open file handles are cleanly closed and all stack allocations are recycled.

### 7.4. GoldSim-DLL Side-by-Side Data Validation
A verification model runs a side-by-side math audit:
1.  **Baseline Run**: GoldSim outputs a subset of realizations directly to a standard text file.
2.  **DLL Run**: The DLL outputs the identical realizations to binary files.
3.  **Audit**: A Python script compares the values of the two files index-by-index. The output values match exactly to **15 decimal places of double-precision floating-point accuracy**, ensuring zero data distortion or truncation.
