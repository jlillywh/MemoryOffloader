//-----------------------------------------------------------------------------
//   MemoryOffloader.cpp
//   High-Performance RAM Management for GoldSim Monte Carlo Simulations
//   (c) 2026 Jason Lillywhite
//-----------------------------------------------------------------------------

#include <windows.h>
#include <string>
#include <vector>
#include <mutex>
#include <fstream>
#include <sstream>
#include <cstdarg>
#include <cstring>
#include <cstdint>
#include <set>

// GoldSim API Enumerations
enum XFMethodID
{
    XF_INITIALIZE = 0,
    XF_CALCULATE = 1,
    XF_REP_VERSION = 2,
    XF_REP_ARGUMENTS = 3,
    XF_CLEANUP = 99
};

enum XFStatusID
{
    XF_SUCCESS = 0,
    XF_FAILURE = 1,
    XF_CLEANUP_NOW = 99,
    XF_FAILURE_WITH_MSG = -1,
    XF_INCREASE_MEMORY = -2
};

// Global Configuration Settings & State
static std::string s_output_dir = ".\\";
static std::string s_file_prefix = "offloaded_data";
static bool s_single_file = false;
static bool s_write_csv = true;   // also write every realization to one CSV
static std::string s_csv_file = "";   // that CSV, relative to the DLL's folder; "" = <file_prefix>_all.csv
static int s_log_level = 2; // 0=OFF, 1=ERROR, 2=INFO, 3=DEBUG
static bool s_config_loaded = false;

// Log deduplication state tracking
static std::set<int> s_started_realizations;
static std::mutex s_started_realizations_mutex;

static bool s_initialized_logged = false;
static std::mutex s_init_log_mutex;

static bool s_cleanup_logged = false;
static std::mutex s_cleanup_log_mutex;

// Thread-Local buffering structures
static std::mutex s_buffers_mutex;
struct ThreadBuffer;
static std::vector<ThreadBuffer*> s_all_thread_buffers;

// Forward declaration of FlushBuffer
void FlushBuffer(int realization, const std::vector<char>& data);

struct ThreadBuffer {
    int realization_id;
    std::vector<char> data;

    ThreadBuffer() : realization_id(-1) {
        std::lock_guard<std::mutex> lock(s_buffers_mutex);
        s_all_thread_buffers.push_back(this);
    }

    ~ThreadBuffer() {
        if (realization_id != -1 && !data.empty()) {
            FlushBuffer(realization_id, data);
        }
        std::lock_guard<std::mutex> lock(s_buffers_mutex);
        for (auto it = s_all_thread_buffers.begin(); it != s_all_thread_buffers.end(); ++it) {
            if (*it == this) {
                s_all_thread_buffers.erase(it);
                break;
            }
        }
    }
};

// Shared Mutexes for Thread Safety
static std::mutex s_log_mutex;
static std::mutex s_write_mutex;

// Static error message buffer for GoldSim
static char s_error_buf[512];
static HMODULE s_hModule = NULL;

// DLL Entry Point to capture module handle
BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH)
    {
        s_hModule = hModule;
    }
    return TRUE;
}

// Utility to get the absolute path of the directory containing the DLL
std::string GetDLLDirectory()
{
    char path[MAX_PATH];
    if (GetModuleFileNameA(s_hModule, path, MAX_PATH) > 0)
    {
        std::string s(path);
        size_t pos = s.find_last_of("\\/");
        if (pos != std::string::npos)
        {
            return s.substr(0, pos + 1);
        }
    }
    return ".\\";
}

// Utility to check if a path is absolute
bool IsAbsolutePath(const std::string& path)
{
    if (path.length() >= 2 && path[1] == ':') return true;
    if (path.length() >= 1 && (path[0] == '\\' || path[0] == '/')) return true;
    return false;
}

// Utility to get full path (relative to DLL directory if not absolute)
std::string GetFullPath(const std::string& relative_or_absolute_path)
{
    if (IsAbsolutePath(relative_or_absolute_path))
    {
        return relative_or_absolute_path;
    }
    return GetDLLDirectory() + relative_or_absolute_path;
}

// Thread-safe logging function
void Log(int level, const char* fmt, ...)
{
    if (level > s_log_level) return;

    std::lock_guard<std::mutex> lock(s_log_mutex);
    static bool s_first_log = true;

    std::string log_path = GetDLLDirectory() + "MemoryOffloader.log";
    FILE* f = nullptr;
    
    // Open in write mode for the first message to clear old logs, append mode thereafter
    if (fopen_s(&f, log_path.c_str(), s_first_log ? "w" : "a") == 0 && f)
    {
        if (s_first_log)
        {
            fprintf(f, "--- MemoryOffloader Log Initialized ---\n");
            s_first_log = false;
        }

        SYSTEMTIME st;
        GetLocalTime(&st);
        const char* tag = "INFO ";
        if (level == 1)      tag = "ERROR";
        else if (level == 3) tag = "DEBUG";

        fprintf(f, "[%04d-%02d-%02d %02d:%02d:%02d.%03d] [%s] ", 
                st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, tag);

        va_list ap;
        va_start(ap, fmt);
        vfprintf(f, fmt, ap);
        va_end(ap);

        fprintf(f, "\n");
        fclose(f);
    }
}

// Recursive directory creation helper
bool CreateDirectoryRecursive(const std::string& dir)
{
    if (dir.empty()) return true;
    if (CreateDirectoryA(dir.c_str(), NULL))
    {
        return true;
    }
    DWORD err = GetLastError();
    if (err == ERROR_ALREADY_EXISTS) return true;
    if (err == ERROR_PATH_NOT_FOUND)
    {
        size_t pos = dir.find_last_of("\\/");
        if (pos != std::string::npos)
        {
            std::string parent = dir.substr(0, pos);
            if (CreateDirectoryRecursive(parent))
            {
                return CreateDirectoryA(dir.c_str(), NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
            }
        }
    }
    return false;
}

// String trim helpers
std::string Trim(const std::string& str)
{
    size_t first = str.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    size_t last = str.find_last_not_of(" \t\r\n");
    return str.substr(first, (last - first + 1));
}

// Load configurations from config file
void LoadConfig()
{
    if (s_config_loaded) return;

    std::string config_path = GetDLLDirectory() + "MemoryOffloader.cfg";
    std::ifstream file(config_path);
    
    Log(2, "Loading configuration from: %s", config_path.c_str());

    if (!file.is_open())
    {
        Log(2, "Config file not found, using default values.");
        s_config_loaded = true;
        return;
    }

    std::string line;
    while (std::getline(file, line))
    {
        // Strip comments
        size_t comment_pos = line.find('#');
        if (comment_pos != std::string::npos)
        {
            line = line.substr(0, comment_pos);
        }
        line = Trim(line);
        if (line.empty()) continue;

        size_t eq_pos = line.find('=');
        if (eq_pos == std::string::npos) continue;

        std::string key = Trim(line.substr(0, eq_pos));
        std::string val = Trim(line.substr(eq_pos + 1));

        if (key == "output_directory")
        {
            s_output_dir = val;
            if (!s_output_dir.empty() && s_output_dir.back() != '\\' && s_output_dir.back() != '/')
            {
                s_output_dir += "\\";
            }
        }
        else if (key == "file_prefix")
        {
            s_file_prefix = val;
        }
        else if (key == "single_file")
        {
            s_single_file = (val == "true" || val == "1" || val == "yes");
        }
        else if (key == "csv_file")
        {
            s_csv_file = val;
        }
        else if (key == "write_csv")
        {
            s_write_csv = (val == "true" || val == "1" || val == "yes");
        }
        else if (key == "log_level")
        {
            try
            {
                s_log_level = std::stoi(val);
            }
            catch (...)
            {
                s_log_level = 2;
            }
        }
    }
    
    Log(2, "Configuration loaded: output_dir='%s', prefix='%s', single_file=%d, write_csv=%d, csv_file='%s', log_level=%d", 
        s_output_dir.c_str(), s_file_prefix.c_str(), s_single_file, s_write_csv, s_csv_file.c_str(), s_log_level);
    s_config_loaded = true;
}

// Setup GoldSim error response
void SetGoldSimError(double* outargs, int* status, const char* msg)
{
    strncpy_s(s_error_buf, sizeof(s_error_buf), msg, _TRUNCATE);
    *(ULONG_PTR*)outargs = (ULONG_PTR)s_error_buf;
    *status = XF_FAILURE_WITH_MSG;
    Log(1, "GoldSim Error Set: %s", msg);
}

// Binary record header (see the README): int32 realization, float64 time, uint32 N, then N float64
#pragma pack(push, 1)
struct RecordHeader
{
    int32_t realization_id;
    double current_timestep;
    uint32_t data_length;
};
#pragma pack(pop)

// Write buffered records as CSV text: "realization,time,v1..vN" (header only when the file is new or empty).
// Values use %.17g, so they read back exactly as the doubles GoldSim sent.
void WriteCsv(const std::string& csv_path, const std::vector<char>& data, bool append)
{
    FILE* f = nullptr;
    if (fopen_s(&f, csv_path.c_str(), append ? "ab" : "wb") != 0 || !f)
    {
        Log(1, "MemoryOffloader: Failed to open CSV file: %s", csv_path.c_str());
        return;
    }
    std::vector<char> io_buf(1 << 16);   // per call: realizations may flush on several threads at once
    setvbuf(f, io_buf.data(), _IOFBF, io_buf.size());
    fseek(f, 0, SEEK_END);
    bool need_header = (ftell(f) == 0);

    size_t pos = 0;
    while (pos + sizeof(RecordHeader) <= data.size())
    {
        RecordHeader h;
        memcpy(&h, data.data() + pos, sizeof(h));
        pos += sizeof(h);
        if (pos + h.data_length * sizeof(double) > data.size())
        {
            Log(1, "MemoryOffloader: CSV writer found a cut-short record in %s", csv_path.c_str());
            break;
        }
        if (need_header)
        {
            fprintf(f, "realization,time");
            for (uint32_t i = 1; i <= h.data_length; ++i) fprintf(f, ",v%u", i);
            fprintf(f, "\r\n");
            need_header = false;
        }
        fprintf(f, "%d,%.17g", h.realization_id, h.current_timestep);
        for (uint32_t i = 0; i < h.data_length; ++i)
        {
            double v;
            memcpy(&v, data.data() + pos + i * sizeof(double), sizeof(double));
            fprintf(f, ",%.17g", v);
        }
        fprintf(f, "\r\n");
        pos += h.data_length * sizeof(double);
    }
    fclose(f);
}

// The one CSV that collects every realization
std::string CsvPath()
{
    return GetFullPath(s_csv_file.empty() ? s_file_prefix + "_all.csv" : s_csv_file);
}

// A run starts with realization 1 (0 in a deterministic run). With "Run in separate process" GoldSim
// starts a new process, and calls Initialize, for EVERY realization, so the shared files cannot be
// cleared in Initialize: that would wipe the realizations already written. Clear them here instead.
void StartRunFiles()
{
    std::lock_guard<std::mutex> lock(s_write_mutex);
    FILE* f = nullptr;
    if (s_write_csv)
    {
        std::string csv_path = CsvPath();
        if (fopen_s(&f, csv_path.c_str(), "wb") == 0 && f) fclose(f);
        else Log(1, "MemoryOffloader: Failed to start CSV file: %s", csv_path.c_str());
    }
    if (s_single_file)
    {
        std::string dat_path = GetFullPath(s_output_dir) + s_file_prefix + ".dat";
        if (fopen_s(&f, dat_path.c_str(), "wb") == 0 && f) fclose(f);
        else Log(1, "MemoryOffloader: Failed to start output file: %s", dat_path.c_str());
    }
    Log(2, "New run (realization 1): output files started.");
}

// Helper to flush memory buffer to disk
void FlushBuffer(int realization, const std::vector<char>& data)
{
    if (data.empty() || realization == -1) return;

    std::string full_output_path = GetFullPath(s_output_dir);
    std::string dat_path;

    if (s_single_file)
    {
        dat_path = full_output_path + s_file_prefix + ".dat";
        std::lock_guard<std::mutex> lock(s_write_mutex);
        FILE* f = nullptr;
        if (fopen_s(&f, dat_path.c_str(), "ab") == 0 && f)
        {
            fwrite(data.data(), 1, data.size(), f);
            fclose(f);
        }
        else
        {
            Log(1, "MemoryOffloader: Failed to open single file for flushing: %s", dat_path.c_str());
        }
    }
    else
    {
        dat_path = full_output_path + s_file_prefix + "_R" + std::to_string(realization) + ".dat";
        FILE* f = nullptr;
        if (fopen_s(&f, dat_path.c_str(), "wb") == 0 && f) // wb since it's a new realization file
        {
            fwrite(data.data(), 1, data.size(), f);
            fclose(f);
        }
        else
        {
            Log(1, "MemoryOffloader: Failed to open realization file for flushing: %s", dat_path.c_str());
        }
    }
    if (s_write_csv)
    {
        std::lock_guard<std::mutex> lock(s_write_mutex);
        WriteCsv(CsvPath(), data, true);
    }
}

// -----------------------------------------------------------------------------
// Core Engine Helper Implementations
// -----------------------------------------------------------------------------

void Initialize(int* status, double* outargs)
{
    *status = XF_SUCCESS;
    LoadConfig();
    
    // Reset log-once states and buffers on initialization
    {
        std::lock_guard<std::mutex> lock(s_started_realizations_mutex);
        s_started_realizations.clear();
    }
    {
        std::lock_guard<std::mutex> lock(s_init_log_mutex);
        s_initialized_logged = false;
    }
    {
        std::lock_guard<std::mutex> lock(s_cleanup_log_mutex);
        s_cleanup_logged = false;
    }
    {
        std::lock_guard<std::mutex> lock(s_buffers_mutex);
        for (auto* tb : s_all_thread_buffers)
        {
            if (tb)
            {
                tb->realization_id = -1;
                tb->data.clear();
            }
        }
    }

    std::string full_output_path = GetFullPath(s_output_dir);
    
    bool log_init = false;
    {
        std::lock_guard<std::mutex> lock(s_init_log_mutex);
        if (!s_initialized_logged)
        {
            s_initialized_logged = true;
            log_init = true;
        }
    }
    if (log_init)
    {
        Log(2, "Initializing simulation. Ensuring output directory exists: %s", full_output_path.c_str());
    }

    if (!CreateDirectoryRecursive(full_output_path))
    {
        std::string err_msg = "MemoryOffloader: Failed to create output directory: " + full_output_path;
        SetGoldSimError(outargs, status, err_msg.c_str());
        return;
    }

}

void Calculate(int* status, double* inargs, double* outargs)
{
    *status = XF_SUCCESS;
    outargs[0] = 0.0; // Default: failure status flag returned to GoldSim

    // 1. Extract positional scalar inputs
    int realization = static_cast<int>(inargs[0]);
    double timestep = inargs[1];
    int array_size = static_cast<int>(inargs[2]);
    int log_flag = static_cast<int>(inargs[3]);

    // Dynamically update log level if valid flag is provided
    if (log_flag >= 0 && log_flag <= 3)
    {
        s_log_level = log_flag;
    }

    bool is_first_realization_log = false;
    {
        std::lock_guard<std::mutex> lock(s_started_realizations_mutex);
        if (s_started_realizations.find(realization) == s_started_realizations.end())
        {
            s_started_realizations.insert(realization);
            is_first_realization_log = true;
        }
    }
    if (is_first_realization_log)
    {
        Log(3, "Realization %d started. (ArraySize=%d, LogFlag=%d)", 
            realization, array_size, log_flag);
    }

    // 2. Thread-local buffer setup
    thread_local static ThreadBuffer tl_buf;

    // Detect realization change on this thread
    if (tl_buf.realization_id != realization)
    {
        if (tl_buf.realization_id != -1 && !tl_buf.data.empty())
        {
            FlushBuffer(tl_buf.realization_id, tl_buf.data);
            tl_buf.data.clear();
        }
        tl_buf.realization_id = realization;
        if (realization <= 1)
        {
            StartRunFiles();
        }
    }

    if (array_size <= 0)
    {
        SetGoldSimError(outargs, status, "MemoryOffloader: Invalid array size passed. Must be > 0.");
        return;
    }

    // 3. Prepare binary record payload (layout: RecordHeader, then the values)
    RecordHeader header;
    header.realization_id = realization;
    header.current_timestep = timestep;
    header.data_length = static_cast<uint32_t>(array_size);

    double* array_data = &inargs[4];

    // 4. Buffer the data in memory (append header and doubles)
    const char* header_ptr = reinterpret_cast<const char*>(&header);
    tl_buf.data.insert(tl_buf.data.end(), header_ptr, header_ptr + sizeof(RecordHeader));

    const char* data_ptr = reinterpret_cast<const char*>(array_data);
    tl_buf.data.insert(tl_buf.data.end(), data_ptr, data_ptr + array_size * sizeof(double));

    // Success! Return success status flag to GoldSim
    outargs[0] = 1.0;
}

void Close(int* status)
{
    *status = XF_SUCCESS;
    bool log_cleanup = false;
    {
        std::lock_guard<std::mutex> lock(s_cleanup_log_mutex);
        if (!s_cleanup_logged)
        {
            s_cleanup_logged = true;
            log_cleanup = true;
        }
    }
    if (log_cleanup)
    {
        Log(2, "Cleaning up and closing MemoryOffloader simulation resources. Flushing remaining buffers.");
    }

    // Flush any remaining active buffers
    {
        std::lock_guard<std::mutex> lock(s_buffers_mutex);
        for (auto* tb : s_all_thread_buffers)
        {
            if (tb && tb->realization_id != -1 && !tb->data.empty())
            {
                FlushBuffer(tb->realization_id, tb->data);
                tb->data.clear();
                tb->realization_id = -1;
            }
        }
    }
}

// -----------------------------------------------------------------------------
// GoldSim DLL Export Function Entry Point
// -----------------------------------------------------------------------------
extern "C" void __declspec(dllexport) MemoryOffloader(int methodID, int* status, double* inargs, double* outargs)
{
    switch (methodID)
    {
    case XF_REP_VERSION:
        outargs[0] = 1.20; // Reporting DLL version
        *status = XF_SUCCESS;
        break;

    case XF_REP_ARGUMENTS:
        // By returning -1 for inputs, we signal that inputs are dynamic/not strictly verified by size.
        // This is necessary because the size of the stochastic footprint vector can change per model run.
        outargs[0] = -1.0; 
        outargs[1] = 1.0;  // Returns 1 output (the success flag)
        *status = XF_SUCCESS;
        break;

    case XF_INITIALIZE:
        Initialize(status, outargs);
        break;

    case XF_CALCULATE:
        Calculate(status, inargs, outargs);
        break;

    case XF_CLEANUP:
        Close(status);
        break;

    default:
        *status = XF_FAILURE;
        break;
    }
}
