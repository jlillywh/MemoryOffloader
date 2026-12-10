#!/usr/bin/env python3
#-----------------------------------------------------------------------------
#   reconstruct_text.py
#   Reconstruct GoldSim Vector History Text File from Binary Offloader Data
#   (c) 2026 Jason Lillywhite
#-----------------------------------------------------------------------------

import os
import sys
import glob
import struct
import time

def find_paths():
    # Get the directory of the script
    script_dir = os.path.dirname(os.path.abspath(__file__))
    
    # 1. Detect scratch directory
    # Try relative to script location first
    scratch_dirs = [
        os.path.join(script_dir, "scratch"),
        "demo_model/scratch",
        "scratch",
    ]
    scratch_dir = None
    for d in scratch_dirs:
        if os.path.exists(d):
            scratch_dir = d
            break
            
    # 2. Detect output file destination
    # Check parent folder for a sibling 'demonstration' folder
    parent_dir = os.path.dirname(script_dir)
    sibling_demo = os.path.join(parent_dir, "demonstration")
    
    output_files = []
    if os.path.exists(sibling_demo):
        output_files.append(os.path.join(sibling_demo, "Vector_History_Output.txt"))
        
    output_files.extend([
        "demonstration/Vector_History_Output.txt",
        "Vector_History_Output.txt"
    ])
    
    output_file = None
    for f in output_files:
        parent = os.path.dirname(f)
        if not parent or os.path.exists(parent):
            output_file = f
            break
            
    return scratch_dir, output_file

def main():
    print("=== GoldSim Vector History Reconstructor ===")
    scratch_dir, output_file = find_paths()
    
    if not scratch_dir:
        print("Error: Could not find scratch directory containing binary data.")
        sys.exit(1)
        
    print(f"Reading binary data from: {scratch_dir}")
    print(f"Writing text output to:   {output_file}")
    
    # 1. Find all binary files
    search_pattern = os.path.join(scratch_dir, "stochastic_data_R*.dat")
    bin_files = glob.glob(search_pattern)
    
    if not bin_files:
        print(f"Error: No binary files found matching: {search_pattern}")
        sys.exit(1)
        
    # Parse realization IDs and sort files
    realization_files = []
    for filepath in bin_files:
        basename = os.path.basename(filepath)
        # Extract R_ID from stochastic_data_R{ID}.dat
        try:
            r_id_str = basename.split("_R")[-1].split(".dat")[0]
            r_id = int(r_id_str)
            realization_files.append((r_id, filepath))
        except ValueError:
            continue
            
    realization_files.sort(key=lambda x: x[0])
    num_realizations = len(realization_files)
    print(f"Found {num_realizations} realization files.")
    
    # 2. Parse binary data
    # Header format: i = int32 (4 bytes), d = double (8 bytes), I = uint32 (4 bytes)
    header_format = "=idI"
    header_size = struct.calcsize(header_format)
    
    # We will organize data by:
    # timesteps[t] = timestep_value
    # data_matrix[realization_idx][timestep_idx] = list of double values (vector)
    timesteps = []
    data_matrix = [None] * num_realizations
    vector_size = None
    
    start_time = time.time()
    
    for idx, (r_id, filepath) in enumerate(realization_files):
        print(f"  Parsing R{r_id}... ", end="", flush=True)
        
        filesize = os.path.getsize(filepath)
        records = []
        bytes_read = 0
        
        with open(filepath, "rb") as f:
            while bytes_read < filesize:
                header_bytes = f.read(header_size)
                if not header_bytes or len(header_bytes) < header_size:
                    break
                bytes_read += header_size
                
                realization, timestep, array_size = struct.unpack(header_format, header_bytes)
                
                if vector_size is None:
                    vector_size = array_size
                
                # Verify consistency
                if array_size != vector_size:
                    print(f"\nError: Inconsistent array size {array_size} in realization {r_id} (expected {vector_size})")
                    sys.exit(1)
                    
                # Read array values
                data_format = f"={array_size}d"
                data_size = struct.calcsize(data_format)
                data_bytes = f.read(data_size)
                bytes_read += data_size
                
                if len(data_bytes) < data_size:
                    print(f"\nError: Incomplete record in {filepath}")
                    sys.exit(1)
                    
                values = struct.unpack(data_format, data_bytes)
                records.append(values)
                
                # Keep track of timesteps (only once, from the first realization)
                if idx == 0:
                    timesteps.append(timestep)
                    
        data_matrix[idx] = records
        print("Done.")
        
    parse_time = time.time() - start_time
    print(f"Successfully parsed binary data in {parse_time:.2f} seconds.")
    
    # Align timestep counts (in case some runs are incomplete or contain stale data)
    num_timesteps = min(len(records) for records in data_matrix)
    for idx, records in enumerate(data_matrix):
        if len(records) > num_timesteps:
            data_matrix[idx] = records[:num_timesteps]
            
    # Clip the timesteps reference list as well
    if len(timesteps) > num_timesteps:
        timesteps = timesteps[:num_timesteps]
        
    print(f"Total Timesteps (aligned): {num_timesteps}")
    print(f"Vector size (N): {vector_size}")
    
    # 3. Write reconstructed text file
    print("Writing reconstructed text file...")
    start_time = time.time()
    
    # Pre-format timesteps to optimize inner loop performance
    formatted_timesteps = []
    for t_val in timesteps:
        if t_val.is_integer():
            formatted_timesteps.append(str(int(t_val)))
        else:
            formatted_timesteps.append(f"{t_val:.4f}")
            
    os.makedirs(os.path.dirname(output_file), exist_ok=True)
    
    with open(output_file, "w") as f:
        # Top Metadata Headers
        f.write("!GoldSim Version: 15.0.0319\n")
        # Mimic model file name from default
        f.write("!Model File: ExampleMC_model.gsm\n")
        
        current_date_str = time.strftime("%-m/%-d/%Y %-H:%M")
        f.write(f"!Simulation Time: {current_date_str}\n")
        f.write(f"!Export Time: {current_date_str}\n")
        f.write("!Result Name: Export Vector History\n")
        f.write("!Result Path: \\\n")
        f.write("!Result Description: (none)\n")
        f.write(f"!Time Points: {num_timesteps}\n")
        f.write(f"!Realizations: {num_realizations}\n")
        
        # Weights header (tab separated list of '1' for each realization)
        weights_line = "!Weights:\t" + "\t".join(["1"] * num_realizations) + "\n"
        f.write(weights_line)
        f.write("\n")
        
        # Realizations header column names: #1\t#2\t...\t#100\t
        realizations_header = "\t".join([f"#{r_id}" for r_id, _ in realization_files]) + "\t"
        
        # Write each vector element block
        for v in range(vector_size):
            if v == 0 or (v + 1) % 10 == 0:
                percent = (v + 1) / vector_size * 100
                print(f"  Writing vector element {v+1}/{vector_size} ({percent:.0f}%)...", flush=True)
                
            f.write(f"!Result: Rand_Corr_Output[{v+1}]\n")
            f.write("!Unit: -\n")
            f.write(f"(day)\t{realizations_header}\n")
            
            # Write data rows for this vector element across all timesteps
            for t in range(num_timesteps):
                t_str = formatted_timesteps[t]
                    
                # Read value for index v, timestep t, across all realizations
                vals = []
                for r_idx in range(num_realizations):
                    val = data_matrix[r_idx][t][v]
                    # Format float using standard 7 significant digits
                    vals.append(f"{val:.7g}")
                    
                row_line = f"{t_str}\t" + "\t".join(vals) + "\t\n"
                f.write(row_line)
                
    write_time = time.time() - start_time
    print(f"Successfully wrote text file in {write_time:.2f} seconds.")
    print("Reconstruction complete!")

if __name__ == "__main__":
    main()
