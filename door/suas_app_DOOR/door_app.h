#pragma once

void door_app_start(void);     // called after Wi-Fi GOT IP (or even before)
void door_trigger_open(void);  // called by rc522 task when tag is valid
