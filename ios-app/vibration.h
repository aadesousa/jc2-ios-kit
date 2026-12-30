// Plays the game's rumble on the controller, on the phone itself, or on both, as the player chose.
// Any thread, unless it says otherwise.
#pragma once

#include <cstdint>

#ifdef __OBJC__
@class GCController;
#endif

namespace vibration {

// The numbers are kept in the preferences.
enum Mode : int { kController = 0, kPhone = 1, kBoth = 2, kOff = 3 };

// Starts following the app in and out of the foreground. Main thread, once.
void Start();

bool PhoneSupported();

// Whether the controller in use lacks motors that iOS can drive. False without a controller.
bool ControllerUnsupported();

#ifdef __OBJC__
// The controller in use, or nil. Ends what the one before was playing. Main thread.
void SetController(GCController* controller);
#endif

// What the game last asked of the pad's motors, 0 to 65535.
void SetMotors(uint16_t low, uint16_t high);

// The player's choice. It applies at once.
void SetMode(int mode);

// False while the game stands still.
void SetAllowed(bool allowed);

// A short sample where the player chose, so that the choice can be felt.
void PlaySample();

// Three pulses there, half a second each: full strength, a hit in a fight, and the weak rumble of a fall.
void PlayTest();

}  // namespace vibration
