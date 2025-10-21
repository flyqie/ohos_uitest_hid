#ifndef UITEST_AGENT_HID_LIBRARY_H
#define UITEST_AGENT_HID_LIBRARY_H

#include <stdio.h>
#include <unistd.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <hilog/log.h>
#include "vendor/ohos/extension_c_api.h"
#include <libwebsockets.h>
#include <yyjson.h>
#include "queue.h"

struct per_session_data {
};

typedef struct {
    char* token;
    int agent_debug;
    int port;
} AgentConfig;

extern struct UiTestPort g_UiTestPort;
extern struct LowLevelFunctions g_LowLevelFunctions;
extern struct lws_context *g_lwsContext;
extern AgentConfig g_AgentConfig;
extern Queue *g_MsgQueue;

// 入口函数
RetCode UiTestExtension_OnInit(struct UiTestPort port, size_t argc, char **argv);
// 执行函数
RetCode UiTestExtension_OnRun();

void AGENT_OHOS_LOG(LogLevel level, const char* fmt, ...);

#endif // UITEST_AGENT_HID_LIBRARY_H