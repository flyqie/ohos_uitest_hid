#include "uitest.h"

#include <errno.h>
#include <window_manager/oh_display_manager.h>

int UiTest_getScreenWidth() {
    int32_t width;
    if (OH_NativeDisplayManager_GetDefaultDisplayWidth(&width) != DISPLAY_MANAGER_OK) {
        return -2;
    }
    return width;
}

int UiTest_getScreenHeight() {
    int32_t height;
    if (OH_NativeDisplayManager_GetDefaultDisplayHeight(&height) != DISPLAY_MANAGER_OK) {
        return -2;
    }
    return height;
}

int UiTest_InjectionPtr(enum ActionStage stage, int x, int y) {
    if (g_LowLevelFunctions.atomicTouch == NULL) {
        AGENT_OHOS_LOG(LOG_ERROR, "%s: g_LowLevelFunctions is nullptr", __func__);
        return -1;
    }
    if (g_LowLevelFunctions.atomicTouch(stage, x, y) == RETCODE_SUCCESS) {
        return 0;
    }
    return -2;
}

void *UiTest_InjectionConsumer(void *arg) {
    Queue *q = arg;
    while (true) {
        InjectionEvent *val = queue_pop(q);
        if (!val) {
            // 队列停止，退出
            break;
        }
        if (val->type == InjectionType_PTR) {
            UiTest_InjectionPtr(val->stage, val->x, val->y);
        }
        free(val);
    }
    AGENT_OHOS_LOG(LOG_INFO, "%s: Exited", __func__);
    return NULL;
}
