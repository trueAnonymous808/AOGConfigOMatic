// zNetUpdate - the only addition to the original Keya (chriskinal UM982) firmware: firmware update over Ethernet from AgIO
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

// every steering output off, as when AgOpenGPS stops steering: the driver's enable / relay off and the PWM 0 (the
// Keya gets its disable command from motorDrive)
void netUpdateStopOutputs()
{
    watchdogTimer = WATCHDOG_FORCE_VALUE;
    if (steerConfig.CytronDriver) digitalWrite(PWM2_RPWM, steerConfig.IsRelayActiveHigh ? 1 : 0);
    else digitalWrite(DIR1_RL_ENABLE, 0);
    pwmDrive = 0;
    motorDrive();
}

// parsePacket() blocks when Ethernet is not running
void netUpdateSetup()
{
    if (Ethernet_running) netUpdate.begin("Keya (OTA), " __DATE__ " " __TIME__, netUpdateAllowed, netUpdateStopOutputs);
}

void netUpdatePoll()
{
    if (Ethernet_running) netUpdate.poll();
}
