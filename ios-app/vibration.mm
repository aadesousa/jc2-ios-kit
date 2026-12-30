#include "vibration.h"

#import <CoreHaptics/CoreHaptics.h>
#import <Foundation/Foundation.h>
#import <GameController/GameController.h>
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>

namespace {

// Which part of the rumble a haptic engine plays.
enum class Part {
  kPhone,       // both motors on the phone's small actuator
  kWholePad,    // both motors on a controller that iOS offers as one
  kLeftHandle,  // the heavy motor
  kRightHandle  // the light motor
};

}  // namespace

// One haptic engine. Used only on the queue below.
@interface HapticMotor : NSObject
- (instancetype)initWithEngine:(CHHapticEngine*)engine part:(Part)part;
- (void)setLow:(float)low high:(float)high;  // the pad's heavy and light motor, 0 to 1
- (void)rest;                                // nothing plays and the engine stops, until the next strength
- (void)retire;                              // for good
- (void)revive;                              // tries again after it had given up
@end

namespace {

std::atomic<uint32_t> g_motors{0};  // low in the lower half, high in the upper
std::atomic<int> g_mode{vibration::kOff};
std::atomic<bool> g_allowed{false};
std::atomic<bool> g_foreground{true};
std::atomic<bool> g_pad_unsupported{false};
std::atomic<uint32_t> g_sample{0};      // plays instead of the game's, also while that stands still
std::atomic<uint32_t> g_sample_run{0};  // a new sample ends the one before it

dispatch_queue_t Queue() {
  static dispatch_queue_t queue = dispatch_queue_create("vibration", DISPATCH_QUEUE_SERIAL);
  return queue;
}

// Queue only.
NSArray<HapticMotor*>* g_pad_motors;
int g_logged_failures = 0;  // the log shows the first ones

const char* Name(Part part) {
  switch (part) {
    case Part::kPhone:
      return "iPhone";
    case Part::kWholePad:
      return "controller";
    case Part::kLeftHandle:
      return "controller, left handle";
    case Part::kRightHandle:
      return "controller, right handle";
  }
  return "";
}

void LogFailure(Part part, const char* what, NSError* error) {
  if (g_logged_failures < 20) {
    ++g_logged_failures;
    std::fprintf(stderr, "Rumble: %s: %s: %s\n", Name(part), what,
                 error ? error.localizedDescription.UTF8String : "no reason given");
  }
}

// Core Haptics throws when it is asked something at the wrong moment, for example by a player whose engine
// iOS has stopped. That must never end the game. False after an exception; the log names each kind once.
bool Guarded(Part part, const char* what, void (^call)(void)) {
  @try {
    call();
    return true;
  } @catch (NSException* exception) {
    static NSMutableSet<NSString*>* seen = [NSMutableSet set];
    NSString* line = [NSString stringWithFormat:@"%s: %s: exception %@: %@", Name(part), what, exception.name,
                                                exception.reason];
    @synchronized(seen) {
      if (seen.count < 20 && ![seen containsObject:line]) {
        [seen addObject:line];
        std::fprintf(stderr, "Rumble: %s\n", line.UTF8String);
      }
    }
    return false;
  }
}

HapticMotor* PhoneMotor() {
  static HapticMotor* motor = [] {
    __block CHHapticEngine* engine = nil;
    if (vibration::PhoneSupported()) {
      Guarded(Part::kPhone, "making the engine", ^{
        NSError* error = nil;
        engine = [[CHHapticEngine alloc] initAndReturnError:&error];
        if (!engine) {
          LogFailure(Part::kPhone, "no engine", error);
        }
        engine.playsHapticsOnly = YES;  // keeps it away from the game's sound
        engine.autoShutdownEnabled = YES;
      });
    }
    return [[HapticMotor alloc] initWithEngine:engine part:Part::kPhone];
  }();
  return motor;
}

// Queue only. Brings every motor up to date with the values above.
void ApplyNow() {
  const bool foreground = g_foreground.load();
  const uint32_t sample = g_sample.load();
  const uint32_t motors = !foreground ? 0 : sample ? sample : g_allowed.load() ? g_motors.load() : 0;
  const float low = float(motors & 0xFFFF) / 65535.0f, high = float(motors >> 16) / 65535.0f;
  const int mode = g_mode.load();
  const bool phone = mode == vibration::kPhone || mode == vibration::kBoth;
  const bool pad = mode == vibration::kController || mode == vibration::kBoth;
  [PhoneMotor() setLow:phone ? low : 0 high:phone ? high : 0];
  for (HapticMotor* motor in g_pad_motors) {
    if (foreground) {
      [motor setLow:pad ? low : 0 high:pad ? high : 0];
    } else {
      [motor rest];
    }
  }
}

void Apply() {
  dispatch_async(Queue(), ^{ ApplyNow(); });
}

uint32_t Packed(float low, float high) {
  return uint32_t(low * 65535.0f) | uint32_t(high * 65535.0f) << 16;
}

// Part of a sample: these strengths from `after` milliseconds on, 0 to end it.
void SampleFrom(uint32_t run, int64_t after, uint32_t motors) {
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, after * NSEC_PER_MSEC), Queue(), ^{
    if (g_sample_run.load() == run) {
      g_sample.store(motors);
      ApplyNow();
    }
  });
}

void EndSample() {
  ++g_sample_run;
  g_sample.store(0);
}

}  // namespace

@implementation HapticMotor {
  CHHapticEngine* _engine;
  Part _part;
  id<CHHapticPatternPlayer> _player;
  float _low, _high;
  bool _playing;
  CFTimeInterval _startedAt;  // when the player was started last
  CFTimeInterval _retryAt;    // after a failure, not before this time
  CFTimeInterval _failedAt;
  int _failures;  // close together
  bool _quiet;    // given up
  int _loggedStrengths;
}

- (instancetype)initWithEngine:(CHHapticEngine*)engine part:(Part)part {
  if (!(self = [super init])) {
    return nil;
  }
  _engine = engine;
  _part = part;
  // iOS can stop or reset the engine. What should be playing is then started afresh after a moment.
  __weak HapticMotor* weak = self;
  void (^lost)(void) = ^{
    const CFTimeInterval at = CACurrentMediaTime();
    dispatch_async(Queue(), ^{ [weak lostAt:at]; });
  };
  Guarded(part, "setting up", ^{
    engine.stoppedHandler = ^(CHHapticEngineStoppedReason) { lost(); };
    engine.resetHandler = lost;
  });
  return self;
}

// Drops the player without a word to it: that of an engine that has stopped answers with an exception.
- (void)forget {
  _player = nil;
  _playing = false;
  _low = _high = 0;
}

- (void)lostAt:(CFTimeInterval)at {
  if (_player && _startedAt > at) {
    return;  // the engine was started again before this message came
  }
  const bool played = _playing;
  [self forget];
  if (played) {
    [self failed];
  }
}

// Three failures within a minute and this output stays quiet, until the player's choice changes or the
// controller connects again. Before that, another try after half a second.
- (void)failed {
  const CFTimeInterval now = CACurrentMediaTime();
  _failures = now - _failedAt > 60 ? 1 : _failures + 1;
  _failedAt = now;
  _retryAt = now + 0.4;
  [self forget];
  if (_failures >= 3) {
    _quiet = true;
    std::fprintf(stderr, "Rumble: %s: given up until the choice changes or the controller connects again\n",
                 Name(_part));
    return;
  }
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 500 * NSEC_PER_MSEC), Queue(), ^{ ApplyNow(); });
}

- (void)revive {
  _quiet = false;
  _failures = 0;
  _retryAt = 0;
}

- (void)rest {
  id<CHHapticPatternPlayer> player = _playing ? _player : nil;
  CHHapticEngine* engine = _player ? _engine : nil;
  [self forget];
  if (player) {
    Guarded(_part, "stopping the player", ^{ [player stopAtTime:CHHapticTimeImmediate error:nil]; });
  }
  if (engine) {
    Guarded(_part, "stopping the engine", ^{ [engine stopWithCompletionHandler:nil]; });
  }
}

- (void)retire {
  CHHapticEngine* engine = _engine;
  Guarded(_part, "letting go", ^{
    engine.stoppedHandler = ^(CHHapticEngineStoppedReason) {};
    engine.resetHandler = ^{};
  });
  [self rest];
  _engine = nil;
}

- (bool)play {
  NSError* error = nil;
  if (![_engine startAndReturnError:&error]) {  // does nothing while it runs
    LogFailure(_part, "the engine did not start", error);
    return false;
  }
  if (!_player) {
    const bool phone = _part == Part::kPhone;
    CHHapticEventParameter* intensity = [[CHHapticEventParameter alloc]
        initWithParameterID:CHHapticEventParameterIDHapticIntensity value:1];
    CHHapticEventParameter* sharpness = [[CHHapticEventParameter alloc]
        initWithParameterID:CHHapticEventParameterIDHapticSharpness value:0];
    // A handle has one motor of its own kind, so nothing is said about sharpness there.
    const bool two_motors = phone || _part == Part::kWholePad;
    CHHapticEvent* event =
        [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
                                      parameters:two_motors ? @[ intensity, sharpness ] : @[ intensity ]
                                    relativeTime:0
                                        duration:phone ? 20 : GCHapticDurationInfinite];
    CHHapticPattern* pattern = [[CHHapticPattern alloc] initWithEvents:@[ event ]
                                                            parameters:@[]
                                                                 error:&error];
    if (!pattern) {
      LogFailure(_part, "no pattern", error);
      return false;
    }
    if (phone) {
      id<CHHapticAdvancedPatternPlayer> looping = [_engine createAdvancedPlayerWithPattern:pattern
                                                                                     error:&error];
      looping.loopEnabled = YES;
      _player = looping;
    } else {
      _player = [_engine createPlayerWithPattern:pattern error:&error];
    }
  }
  if (!_player || ![_player startAtTime:CHHapticTimeImmediate error:&error]) {
    LogFailure(_part, "the player did not start", error);
    return false;
  }
  return true;
}

- (void)setLow:(float)low high:(float)high {
  if (!_engine || _quiet) {
    return;
  }
  // Everything that is asked of the engine and the player while they play goes through here.
  if (!Guarded(_part, "playing", ^{ [self changeLow:low high:high]; })) {
    CHHapticEngine* engine = _engine;
    [self failed];
    // In case it still plays: nothing holds the player any more.
    Guarded(_part, "stopping the engine", ^{ [engine stopWithCompletionHandler:nil]; });
  }
}

- (void)changeLow:(float)low high:(float)high {
  if (_part == Part::kLeftHandle) {
    high = 0;
  } else if (_part == Part::kRightHandle) {
    low = 0;
  }
  if (low == _low && high == _high) {
    return;
  }
  NSError* error = nil;
  if (low <= 0 && high <= 0) {
    if (_playing && ![_player stopAtTime:CHHapticTimeImmediate error:&error]) {
      LogFailure(_part, "the player did not stop", error);
      [self rest];  // then the engine must
    }
    _playing = false;
    _low = _high = 0;
    return;
  }
  if (!_playing) {
    if (CACurrentMediaTime() < _retryAt) {
      return;
    }
    if (![self play]) {
      [self failed];
      return;
    }
  }
  if (!_playing) {
    _playing = true;
    _startedAt = CACurrentMediaTime();
  }
  _low = low;
  _high = high;
  // A controller's motors get what the game asks. The phone has one actuator for two motors: as strong
  // as the stronger one, and sharper the more the light motor has the say. It is far smaller than a
  // pad's motors, so weak rumble is lifted: at its true strength it is not felt. 0.4 on the light motor
  // becomes 0.47 instead of 0.28, and faint ticks of 0.02 become 0.10.
  const float strength = _part == Part::kPhone ? std::pow(std::max(low, high * 0.7f), 0.6f)
                                               : std::max(low, high);
  NSMutableArray<CHHapticDynamicParameter*>* parameters = [NSMutableArray array];
  [parameters addObject:[[CHHapticDynamicParameter alloc]
                            initWithParameterID:CHHapticDynamicParameterIDHapticIntensityControl
                                          value:strength
                                   relativeTime:0]];
  if (_part == Part::kPhone || _part == Part::kWholePad) {
    [parameters addObject:[[CHHapticDynamicParameter alloc]
                              initWithParameterID:CHHapticDynamicParameterIDHapticSharpnessControl
                                            value:0.8f * high / (low + high)
                                     relativeTime:0]];
  }
  if (![_player sendParameters:parameters atTime:CHHapticTimeImmediate error:&error]) {
    LogFailure(_part, "the strength was refused", error);
  } else if (_loggedStrengths < 10) {
    ++_loggedStrengths;
    std::fprintf(stderr, "Rumble: low %.2f high %.2f sent to the %s\n", low, high, Name(_part));
  }
}
@end

namespace vibration {

void Start() {
  NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
  // A nil queue: at once, before the app stops.
  [center addObserverForName:UIApplicationWillResignActiveNotification object:nil queue:nil
                  usingBlock:^(NSNotification*) {
                    g_foreground.store(false);
                    EndSample();
                    Apply();
                  }];
  // The app may be suspended when this returns, so the motors must be still by then.
  [center addObserverForName:UIApplicationDidEnterBackgroundNotification object:nil queue:nil
                  usingBlock:^(NSNotification*) {
                    g_foreground.store(false);
                    dispatch_sync(Queue(), ^{ ApplyNow(); });
                  }];
  [center addObserverForName:UIApplicationDidBecomeActiveNotification object:nil queue:nil
                  usingBlock:^(NSNotification*) {
                    g_foreground.store(true);
                    Apply();
                  }];
}

bool PhoneSupported() {
  static const bool supported = [] {
    __block bool answer = false;
    Guarded(Part::kPhone, "asking", ^{ answer = CHHapticEngine.capabilitiesForHardware.supportsHaptics; });
    return answer;
  }();
  return supported;
}

bool ControllerUnsupported() { return g_pad_unsupported.load(); }

void SetController(GCController* controller) {
  g_motors.store(0);  // the game speaks to a new pad afresh
  EndSample();
  __block GCDeviceHaptics* found = nil;
  __block NSSet<GCHapticsLocality>* localities = nil;
  Guarded(Part::kWholePad, "asking", ^{
    found = controller.haptics;
    localities = found.supportedLocalities;
  });
  GCDeviceHaptics* const haptics = found;
  const bool handles = [localities containsObject:GCHapticsLocalityLeftHandle] &&
                       [localities containsObject:GCHapticsLocalityRightHandle];
  const bool supported = handles || [localities containsObject:GCHapticsLocalityDefault];
  g_pad_unsupported.store(controller && !supported);
  if (controller) {
    NSString* list = [[localities.allObjects sortedArrayUsingSelector:@selector(compare:)]
        componentsJoinedByString:@", "];
    std::fprintf(stderr, "Rumble: controller \"%s\" (%s): %s%s%s\n",
                 (controller.vendorName ?: @"Controller").UTF8String, controller.productCategory.UTF8String,
                 haptics ? "haptics in " : "no haptics on iOS",
                 haptics ? (list.length ? list.UTF8String : "no place") : "",
                 !haptics ? "" : handles ? "; the two handles are used" : supported ? "; used as one" : "; not usable");
  }
  dispatch_async(Queue(), ^{
    for (HapticMotor* motor in g_pad_motors) {
      [motor retire];
    }
    NSMutableArray<HapticMotor*>* motors = [NSMutableArray array];
    const auto add = [&](GCHapticsLocality locality, Part part) {
      __block CHHapticEngine* engine = nil;
      Guarded(part, "making the engine", ^{ engine = [haptics createEngineWithLocality:locality]; });
      if (engine) {
        [motors addObject:[[HapticMotor alloc] initWithEngine:engine part:part]];
      } else {
        LogFailure(part, "no engine", nil);
      }
    };
    if (handles) {
      add(GCHapticsLocalityLeftHandle, Part::kLeftHandle);
      add(GCHapticsLocalityRightHandle, Part::kRightHandle);
    } else if (supported) {
      add(GCHapticsLocalityDefault, Part::kWholePad);
    }
    g_pad_motors = motors;
    ApplyNow();
  });
}

void SetMotors(uint16_t low, uint16_t high) {
  const uint32_t motors = uint32_t(low) | uint32_t(high) << 16;
  if (g_motors.exchange(motors) != motors) {
    static std::atomic<bool> logged{false};
    if (motors != 0 && !logged.exchange(true)) {
      std::fprintf(stderr, "Rumble: first request from the game, low %u high %u, choice %d\n", low, high,
                   g_mode.load());
    }
    Apply();
  }
}

void SetMode(int mode) {
  if (g_mode.exchange(mode) != mode) {
    static constexpr const char* kNames[] = {"controller", "iPhone", "both", "off"};
    std::fprintf(stderr, "Rumble: %s\n", mode >= 0 && mode <= kOff ? kNames[mode] : "?");
    dispatch_async(Queue(), ^{
      [PhoneMotor() revive];
      for (HapticMotor* motor in g_pad_motors) {
        [motor revive];
      }
      ApplyNow();
    });
  }
}

void SetAllowed(bool allowed) {
  if (g_allowed.exchange(allowed) != allowed) {
    Apply();
  }
}

void PlaySample() {
  const uint32_t run = ++g_sample_run;
  SampleFrom(run, 0, Packed(0.8f, 0.4f));
  SampleFrom(run, 250, 0);
}

void PlayTest() {
  std::fprintf(stderr, "Rumble: test\n");
  const uint32_t run = ++g_sample_run;
  SampleFrom(run, 0, Packed(1.0f, 1.0f));     // full strength
  SampleFrom(run, 500, 0);
  SampleFrom(run, 1000, Packed(0.4f, 0.4f));  // a medium rumble
  SampleFrom(run, 1500, 0);
  SampleFrom(run, 2000, Packed(0.0f, 0.4f));  // the light motor alone
  SampleFrom(run, 2500, 0);
}

}  // namespace vibration
