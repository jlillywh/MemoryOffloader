#-----------------------------------------------------------------------------
#   generate_test_data.py
#   Utility to generate mock binary data matching MemoryOffloader format
#   (c) 2026 Jason Lillywhite
#-----------------------------------------------------------------------------

import struct
import os

def generate_mock_data(filepath, realization_id, timesteps_count, array_size):
    print(f"Generating mock binary data at: {filepath}")
    
    # Pack formatting: 
    # i = int32 (4 bytes) - Realization ID
    # d = double (8 bytes) - Timestep
    # I = uint32 (4 bytes) - Array size N
    header_format = "=idI"
    
    os.makedirs(os.path.dirname(filepath), exist_ok=True)
    
    with open(filepath, "wb") as f:
        for t in range(1, timesteps_count + 1):
            timestep = float(t)
            
            # Write Header
            header_bytes = struct.pack(header_format, realization_id, timestep, array_size)
            f.write(header_bytes)
            
            # Generate array values
            # Using same formula as TestRunner: (t * 100.0) + (i * 1.5)
            values = [(t * 100.0) + (i * 1.5) for i in range(array_size)]
            
            # Write array values as N doubles
            data_format = f"={array_size}d"
            data_bytes = struct.pack(data_format, *values)
            f.write(data_bytes)
            
    print(f"Mock data generation complete. File size: {os.path.getsize(filepath)} bytes.")

if __name__ == "__main__":
    mock_filepath = os.path.join("scratch", "stochastic_data_R1.dat")
    generate_mock_data(mock_filepath, realization_id=1, timesteps_count=5, array_size=10)
