#-----------------------------------------------------------------------------
#   verify_offloader.py
#   Binary Verification Utility for MemoryOffloader Output Files
#   (c) 2026 Jason Lillywhite
#-----------------------------------------------------------------------------

import os
import sys
import struct

def verify_file(filepath):
    print(f"Reading binary data file: {filepath}")
    if not os.path.exists(filepath):
        print(f"Error: File does not exist: {filepath}")
        return False
        
    filesize = os.path.getsize(filepath)
    print(f"File size: {filesize} bytes")
    
    records_count = 0
    bytes_read = 0
    
    # Pack formatting: 
    # i = int32 (4 bytes) - Realization ID
    # d = double (8 bytes) - Timestep
    # I = uint32 (4 bytes) - Array size N
    header_format = "=idI"
    header_size = struct.calcsize(header_format)
    
    with open(filepath, "rb") as f:
        while bytes_read < filesize:
            header_bytes = f.read(header_size)
            if not header_bytes or len(header_bytes) < header_size:
                if len(header_bytes) > 0:
                    print(f"Warning: Trailing bytes found ({len(header_bytes)} bytes)")
                break
            
            realization, timestep, array_size = struct.unpack(header_format, header_bytes)
            bytes_read += header_size
            
            # Read N doubles
            data_format = f"={array_size}d"
            data_size = struct.calcsize(data_format)
            data_bytes = f.read(data_size)
            bytes_read += data_size
            
            if len(data_bytes) < data_size:
                print(f"Error: Incomplete data record at realization {realization}, timestep {timestep}. Expected {array_size} doubles, read {len(data_bytes)/8} values.")
                return False
                
            values = struct.unpack(data_format, data_bytes)
            records_count += 1
            
            # Print details for first few and last few records
            if records_count <= 3 or bytes_read >= filesize:
                print(f"Record #{records_count}:")
                print(f"  Realization ID : {realization}")
                print(f"  Timestep       : {timestep:.4f}")
                print(f"  Array Size (N) : {array_size}")
                print(f"  First 3 Values : {values[:3]}")
                print(f"  Last 3 Values  : {values[-3:]}")
                print("-" * 40)
                
    print(f"Verification complete. Successfully parsed {records_count} records.")
    return True

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("Usage: python verify_offloader.py <path_to_binary_file>")
        sys.exit(1)
        
    success = verify_file(sys.argv[1])
    sys.exit(0 if success else 1)
