// Test-only stand-in for DISM, sfc and chkdsk. It prints synthetic lines in a chosen encoding and
// exits with a chosen code. The tests never run the real Windows tools. Usage:
//   zeroday_maintenance_helper <mode> <exit-code>
// modes: utf8, utf16, utf16bom, oem, progress, utf16progress, hang, flood, blank
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {
void raw(const std::string& bytes) {
    std::fwrite(bytes.data(), 1, bytes.size(), stdout);
    std::fflush(stdout);
}
std::string wide(const std::string& ascii) {
    std::string out;
    for (const char c : ascii) {
        out.push_back(c);
        out.push_back('\0');
    }
    return out;
}
} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    const std::string mode = argc > 1 ? argv[1] : "utf8";
    const int code = argc > 2 ? std::atoi(argv[2]) : 0;
    if (mode == "utf8") {
        raw("Deployment Image Servicing and Management tool\r\n");
        raw("No component store corruption detected.\r\n");
        raw("The operation completed successfully.\r\n");
    } else if (mode == "utf16bom") {
        raw(std::string("\xFF\xFE") + wide("Beginning system scan.  This process will take some time.\r\r\n"));
        raw(wide("Windows Resource Protection did not find any integrity violations.\r\r\n"));
    } else if (mode == "utf16") {
        raw(wide("Windows Resource Protection found integrity violations.\r\n"));
        raw(wide("Details are included in the CBS.Log\r\n"));
    } else if (mode == "oem") {
        raw("Caf\x82 check: no problems.\r\nWindows has scanned the file system and found no problems.\r\n");
    } else if (mode == "progress") {
        raw("Version: 10.0.19041.1\r\n");
        raw("[                           0.0%                           ]\r");
        raw("[=============              50.0%                           ]\r");
        raw("[==========================100.0%==========================]\r\n");
        raw("No component store corruption detected.\r\n");
    } else if (mode == "utf16progress") {
        raw(wide("Verification 10% complete.\r\r\n"));
        raw(wide("Verification 100% complete.\r\r\n"));
        raw(wide("Windows Resource Protection did not find any integrity violations.\r\r\n"));
    } else if (mode == "flood") {
        for (int i = 0; i < 5000; ++i) raw("line " + std::to_string(i) + "\r\n");
    } else if (mode == "blank") {
        raw("\r\n\r\n");
    } else if (mode == "hang") {
        raw("Started and waiting\r\n");
        for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    return code;
}
