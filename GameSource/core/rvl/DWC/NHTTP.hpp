#include <types.hpp>

struct NHTTPSystemInfo {
    u8 unknown_0x0[0x7cc];
    u32 isStarted;
};

NHTTPSystemInfo *NHTTPi_GetSystemInfoP();

s32 NHTTPStartup(void *alloc, void *free, u32 param_3);

void *NHTTPCreateRequest(const char *url, int param_2, void *buffer, u32 length, void *callback, void *userdata);

s32 NHTTPSendRequestAsync(void *request);

s32 NHTTPDestroyResponse(void *response);

// SSL/HTTPS support functions
s32 NHTTPSetRootCADefault();
s32 NHTTPSetClientCertDefault();
s32 NHTTPSetVerifyOption(u32 option);