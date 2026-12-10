//-----------------------------------------------------------------------------
//   TestRunner.cpp
//   Local Harness for Simulating GoldSim Calls to MemoryOffloader DLL
//   (c) 2026 Jason Lillywhite
//-----------------------------------------------------------------------------

#include <windows.h>
#include <iostream>
#include <vector>
#include <string>

// Define the DLL function pointer signature matching GoldSim API
typedef void (*MemoryOffloaderFn)(int methodID, int* status, double* inargs, double* outargs);

int main()
{
    std::cout << "=== MemoryOffloader Local Simulation Harness ===" << std::endl;

    // Load the DLL
    std::string dll_path = ".\\MemoryOffloader.dll";
    std::cout << "Loading DLL from: " << dll_path << std::endl;
    HMODULE hDLL = LoadLibraryA(dll_path.c_str());
    if (!hDLL)
    {
        std::cerr << "Error: Failed to load MemoryOffloader.dll. Make sure it is compiled and in the same directory." << std::endl;
        return 1;
    }

    // Resolve the exported function
    MemoryOffloaderFn MemoryOffloader = (MemoryOffloaderFn)GetProcAddress(hDLL, "MemoryOffloader");
    if (!MemoryOffloader)
    {
        std::cerr << "Error: Failed to find exported function 'MemoryOffloader' in DLL." << std::endl;
        FreeLibrary(hDLL);
        return 1;
    }
    std::cout << "Successfully resolved 'MemoryOffloader' entry point." << std::endl;

    int status = 0;
    std::vector<double> inargs(100, 0.0);
    std::vector<double> outargs(10, 0.0);

    // 1. Report Version
    std::cout << "\n[1] Calling XF_REP_VERSION..." << std::endl;
    MemoryOffloader(2, &status, inargs.data(), outargs.data());
    if (status == 0)
    {
        std::cout << "  Status: SUCCESS" << std::endl;
        std::cout << "  DLL Version Reported: " << outargs[0] << std::endl;
    }
    else
    {
        std::cerr << "  Status: FAILED (" << status << ")" << std::endl;
    }

    // 2. Report Arguments
    std::cout << "\n[2] Calling XF_REP_ARGUMENTS..." << std::endl;
    MemoryOffloader(3, &status, inargs.data(), outargs.data());
    if (status == 0)
    {
        std::cout << "  Status: SUCCESS" << std::endl;
        std::cout << "  Inputs count (dynamic if -1): " << outargs[0] << std::endl;
        std::cout << "  Outputs count expected: " << outargs[1] << std::endl;
    }
    else
    {
        std::cerr << "  Status: FAILED (" << status << ")" << std::endl;
    }

    // 3. Initialize
    std::cout << "\n[3] Calling XF_INITIALIZE..." << std::endl;
    MemoryOffloader(0, &status, inargs.data(), outargs.data());
    if (status == 0)
    {
        std::cout << "  Status: SUCCESS" << std::endl;
    }
    else if (status == -1)
    {
        char* err_msg = *(char**)outargs.data();
        std::cerr << "  Status: ERROR WITH MSG: " << err_msg << std::endl;
        FreeLibrary(hDLL);
        return 1;
    }
    else
    {
        std::cerr << "  Status: FAILED (" << status << ")" << std::endl;
        FreeLibrary(hDLL);
        return 1;
    }

    // 4. Simulate Timesteps (XF_CALCULATE)
    std::cout << "\n[4] Simulating 5 Timesteps (XF_CALCULATE) for Realization 1..." << std::endl;
    int realization_id = 1;
    int array_size = 10;

    for (int t = 1; t <= 5; ++t)
    {
        double timestep = static_cast<double>(t);
        
        // Prepare inputs:
        // inargs[0] = Realization ID
        // inargs[1] = Timestep
        // inargs[2] = Array Size (N)
        // inargs[3...3+N-1] = Array values
        inargs[0] = static_cast<double>(realization_id);
        inargs[1] = timestep;
        inargs[2] = static_cast<double>(array_size);

        // Fill array data with distinct stochastically-shaped footprint
        for (int i = 0; i < array_size; ++i)
        {
            inargs[3 + i] = (t * 100.0) + (i * 1.5);
        }

        std::cout << "  Sending Timestep " << t << " (Size=" << array_size << ")... ";
        
        MemoryOffloader(1, &status, inargs.data(), outargs.data());

        if (status == 0)
        {
            std::cout << "SUCCESS (Returned success flag = " << outargs[0] << ")" << std::endl;
        }
        else if (status == -1)
        {
            char* err_msg = *(char**)outargs.data();
            std::cerr << "FAILED WITH ERROR MSG: " << err_msg << std::endl;
            break;
        }
        else
        {
            std::cerr << "FAILED (" << status << ")" << std::endl;
            break;
        }
    }

    // 5. Cleanup
    std::cout << "\n[5] Calling XF_CLEANUP..." << std::endl;
    MemoryOffloader(99, &status, inargs.data(), outargs.data());
    if (status == 0)
    {
        std::cout << "  Status: SUCCESS" << std::endl;
    }
    else
    {
        std::cerr << "  Status: FAILED (" << status << ")" << std::endl;
    }

    // Unload the DLL
    FreeLibrary(hDLL);
    std::cout << "\n=== Simulation Harness Execution Complete ===" << std::endl;
    return 0;
}
