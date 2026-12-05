#ifndef DRIVE_MANAGER_H
#define DRIVE_MANAGER_H

#include "data/config.h"
#include "data/can.h"

int Drive_Manager_Init(void);
void Drive_Manager_Task(void *argument);
bool Drive_RxHandler(const CAN_Message_t *msg);

/* Latest limited propulsion request, in tenths of a newton-metre. */
uint16_t Drive_GetRequestedTorqueNmX10(void);

#endif /* DRIVE_MANAGER_H */
