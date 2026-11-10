// Test-only stand-in for DISM, sfc and chkdsk. It prints synthetic lines in a chosen encoding and
// exits with a chosen code. The tests never run the real Windows tools. Usage:
//   zeroday_maintenance_helper <mode> <exit-code>
// modes: utf8, utf16, utf16bom, oem, progress, utf16progress, hang, flood, blank,
//        restore, repairable, scannow, sleep, chkdsk_prompts, chkdsk_work (M23)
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
    } else if (mode == "restore") {  // M23: DISM /RestoreHealth that repaired something
        raw("[==========================100.0%==========================]\r\n");
        raw("The restore operation completed successfully.\r\n");
        raw("The component store corruption was repaired.\r\n");
        raw("The operation completed successfully.\r\n");
    } else if (mode == "repairable") {
        raw("The component store is repairable.\r\n");
        raw("The operation completed successfully.\r\n");
    } else if (mode == "scannow") {
        raw(std::string("\xFF\xFE") + wide("Verification 100% complete.\r\r\n"));
        raw(wide("Windows Resource Protection found corrupt files and successfully repaired them.\r\r\n"));
    } else if (mode == "sleep") {  // a repair that takes a moment and cannot be stopped
        raw("Repair in progress\r\n");
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        raw("Windows Resource Protection did not find any integrity violations.\r\n");
    } else if (mode == "chkdsk_prompts") {  // answers chkdsk-style questions from stdin and echoes them
        raw("The type of the file system is NTFS.\r\nCannot lock current drive.\r\n");
        for (int question = 1; question <= 2; ++question) {
            raw("Would you like to answer question " + std::to_string(question) + "? (Y/N) ");
            char line[16]{};
            if (!std::fgets(line, sizeof(line), stdin)) {
                raw("\r\nAnswer " + std::to_string(question) + ": none\r\n");
                break;
            }
            raw("\r\nAnswer " + std::to_string(question) + ": " + std::string(1, line[0]) + "\r\n");
            if (line[0] == 'Y') {
                raw("This volume will be checked the next time the system restarts.\r\n");
                break;
            }
        }
    } else if (mode == "chkdsk_work") {  // chkdsk that has started working on the volume
        raw("Stage 1: Examining basic file system structure ...\r\n");
        raw("Progress: 1 of 100 done; Stage: 1%; Total: 5%\r\n");
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        raw("Windows has scanned the file system and found no problems.\r\n");
    }
    return code;
}
