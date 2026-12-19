// zNetUpdate - the only addition to the original AIO v4 CANBUS firmware: firmware update over Ethernet from AgIO
// (AogNetUpdate.h, UDP port 2235). Nothing else of the original code is changed.
//
// Wired in: netUpdateSetup() after the Ethernet start, netUpdatePoll() in loop().

#include "AogNetUpdate.h"

AogNetUpdate netUpdate;

// erasing / installing stops the loop for seconds: never while the module steers or the tractor moves (PGN 254)
bool netUpdateAllowed()
{
    return watchdogTimer >= WATCHDOG_THRESHOLD && gpsSpeed < 0.5f;
}

// every steering output off: CAN steering off (one setCurve frame with "not steering" goes out at once), the safety
// valve off, the PWM output 0
void netUpdateStopOutputs()
{
    watchdogTimer = WATCHDOG_FORCE_VALUE;
    intendToSteer = 0;
    digitalWrite(PWM2_RPWM, 0);
    if (Brand != 7)
    {
        pwmDrive = 0;
        motorDrive();
    }
    VBus_Send();
}

void netUpdateSetup()
{
    netUpdate.begin("CANBUS All-In-One (OTA), " __DATE__ " " __TIME__, netUpdateAllowed, netUpdateStopOutputs);
}

void netUpdatePoll()
{
    netUpdate.poll();
}
