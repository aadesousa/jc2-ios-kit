// The player's choices, kept in the app's preferences.
#pragma once

#import <Foundation/Foundation.h>

namespace preferences {

inline NSString* const kVibration = @"Vibration";  // of an older version; only read, for the default of kRumble
inline NSString* const kRumble = @"Rumble";        // vibration::Mode
inline NSString* const kSkipIntros = @"SkipIntroLogos";
inline NSString* const kFasterGraphics = @"FasterGraphics";
inline NSString* const kLongGrapple = @"LongGrapple";
inline NSString* const kView = @"View";  // 0 original, 1 wider, 2 widest
inline NSString* const kFastSprint = @"FastSprint";
inline NSString* const kFastParachute = @"FastParachute";
inline NSString* const kPickupLights = @"PickupLights";
inline NSString* const kFillDisplay = @"FillDisplay";
inline NSString* const kPerformanceDisplay = @"PerformanceDisplay";
inline NSString* const kBackgroundShaders = @"BackgroundShaderCompilation";

inline void RegisterDefaults(bool background_shaders) {
  // Who had the phone's vibration on or off keeps that: 1 is the phone, 3 is off.
  NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
  const bool vibration = ![defaults objectForKey:kVibration] || [defaults boolForKey:kVibration];
  const int rumble = vibration ? 1 : 3;
  [defaults registerDefaults:@{
    kRumble : @(rumble),
    kSkipIntros : @YES,
    kFasterGraphics : @YES,
    kLongGrapple : @YES,
    kView : @1,
    kFastSprint : @YES,
    kFastParachute : @YES,
    kPickupLights : @YES,
    kFillDisplay : @NO,
    kPerformanceDisplay : @NO,
    kBackgroundShaders : @(background_shaders),
  }];
}

inline bool Get(NSString* key) { return [NSUserDefaults.standardUserDefaults boolForKey:key]; }
inline void Set(NSString* key, bool value) {
  [NSUserDefaults.standardUserDefaults setBool:value forKey:key];
}

inline int GetNumber(NSString* key) { return int([NSUserDefaults.standardUserDefaults integerForKey:key]); }
inline void SetNumber(NSString* key, int value) {
  [NSUserDefaults.standardUserDefaults setInteger:value forKey:key];
}

}  // namespace preferences
