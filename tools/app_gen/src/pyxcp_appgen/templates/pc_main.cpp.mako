extern "C" {
#include "xcp.h"
#include "xcp_threads.h"
}

#include <thread>

extern "C" {
void Application_Run(void);
void parse_options(int argc, char **argv, Xcp_OptionsType *options);
Xcp_OptionsType Xcp_Options = {};
}

int main(int argc, char **argv) {
    parse_options(argc, argv, &Xcp_Options);
    Xcp_Init();

    std::thread application_thread(Application_Run);
    XcpThrd_RunThreads();
    application_thread.join();

    XcpHw_Deinit();
    XcpTl_DeInit();
    return 0;
}
