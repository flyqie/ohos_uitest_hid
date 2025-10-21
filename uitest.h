#ifndef UITEST_AGENT_HID_UITEST_H
#define UITEST_AGENT_HID_UITEST_H

#include "agent.h"

enum ActionStage : uint8_t {
    ActionStage_NONE = 0,
    ActionStage_DOWN = 1,
    ActionStage_MOVE = 2,
    ActionStage_UP = 3,
    ActionStage_AXIS_UP = 4,
    ActionStage_AXIS_DOWN = 5,
    ActionStage_AXIS_STOP = 6
};

enum InjectionType : uint8_t {
    InjectionType_PTR = 0
};

typedef struct {
    enum InjectionType type;
    enum ActionStage stage;
    int x;
    int y;
} InjectionEvent;

int UiTest_getScreenWidth();
int UiTest_getScreenHeight();
void *UiTest_InjectionConsumer(void *arg);

#endif //UITEST_AGENT_HID_UITEST_H