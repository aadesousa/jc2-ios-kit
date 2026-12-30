// The player's choices, kept in the app's preferences.
#pragma once

#import <Foundation/Foundation.h>

namespace preferences {

inline NSString* const kVibration = @"Vibration";  // of an older version; only read, for the default of kRumble
inline NSString* const kRumble = @"Rumble";        // vibration::Mode
inline NSString* const kQuickControls = @"QuickControls";
inline NSString* const kSkipIntros = @"SkipIntroLogos";
inline NSString* const kFasterGraphics = @"FasterGraphics";
inline NSString* const kLongGrapple = @"LongGrapple";
inline NSString* const kDoubleAmmo = @"DoubleAmmo";
inline NSString* const kView = @"View";  // 0 original, 1 wider, 2 widest
inline NSString* const kFastSprint = @"FastSprint";
inline NSString* const kFastParachute = @"FastParachute";
inline NSString* const kSharpSteering = @"SharpSteering";
inline NSString* const kPickupLights = @"PickupLights";
inline NSString* const kFreeTether = @"FreeTether";
inline NSString* const kTargetLights = @"TargetLights";
inline NSString* const kLargeMinimap = @"LargeMinimap";
inline NSString* const kFillDisplay = @"FillDisplay";  // of an older version; only read, for the default of kPicture
inline NSString* const kPicture = @"Picture";          // picture::Shape
inline NSString* const kSharperPicture = @"SharperPicture";
inline NSString* const kPerformanceDisplay = @"PerformanceDisplay";
inline NSString* const kBackgroundShaders = @"BackgroundShaderCompilation";

inline void RegisterDefaults(bool background_shaders) {
  // Who had the phone's vibration on or off keeps that: 1 is the phone, 3 is off.
  NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
  const bool vibration = ![defaults objectForKey:kVibration] || [defaults boolForKey:kVibration];
  const int rumble = vibration ? 1 : 3;
  // Who had the screen filled gets it filled by a wide picture.
  const int picture = [defaults boolForKey:kFillDisplay] ? 1 : 0;
  [defaults registerDefaults:@{
    kRumble : @(rumble),
    kQuickControls : @YES,
    kSkipIntros : @YES,
    kFasterGraphics : @YES,
    kLongGrapple : @YES,
    kDoubleAmmo : @YES,
    kView : @1,
    kFastSprint : @YES,
    kFastParachute : @YES,
    kSharpSteering : @YES,
    kPickupLights : @YES,
    kFreeTether : @YES,
    kTargetLights : @YES,
    kLargeMinimap : @YES,
    kPicture : @(picture),
    kSharperPicture : @NO,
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
