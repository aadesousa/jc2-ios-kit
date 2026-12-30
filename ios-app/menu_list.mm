#import "menu_list.h"

#include <cstdio>

#include <rex/settings_registry.h>

#include "controllers.h"
#include "metal_driver.h"
#include "picture.h"
#include "preferences.h"
#include "vibration.h"

@implementation MenuRow {
 @public
  NSString* _title;
  NSString* _key;  // nil for a row without a state
  NSString* _off;
  NSString* _on;
  NSArray<NSString*>* _choices;  // a row with more than two states; its preference is the number of the state
  void (^_chosen)(int);
  NSString* (^_note)(int);
  void (^_action)(void);
  void (^_changed)(BOOL);
}

+ (instancetype)rowWithTitle:(NSString*)title action:(void (^)(void))action {
  MenuRow* row = [[self alloc] init];
  row->_title = title;
  row->_action = [action copy];
  return row;
}

+ (instancetype)toggleWithTitle:(NSString*)title
                            key:(NSString*)key
                            off:(NSString*)off
                             on:(NSString*)on
                        changed:(void (^)(BOOL))changed {
  MenuRow* row = [[self alloc] init];
  row->_title = title;
  row->_key = key;
  row->_off = off;
  row->_on = on;
  row->_changed = [changed copy];
  return row;
}

+ (instancetype)choiceWithTitle:(NSString*)title key:(NSString*)key choices:(NSArray<NSString*>*)choices {
  MenuRow* row = [[self alloc] init];
  row->_title = title;
  row->_key = key;
  row->_choices = [choices copy];
  return row;
}

- (instancetype)chosen:(void (^)(int))chosen note:(NSString* (^)(int))note {
  _chosen = [chosen copy];
  _note = [note copy];
  return self;
}

- (NSString*)value {
  if (_choices) {
    const NSUInteger state = MIN(NSUInteger(preferences::GetNumber(_key)), _choices.count - 1);
    NSString* note = _note ? _note(int(state)) : nil;
    return note ? [NSString stringWithFormat:@"%@ (%@)", _choices[state], note] : _choices[state];
  }
  return _key ? (preferences::Get(_key) ? _on : _off) : nil;
}

- (void)choose {
  if (!_key) {
    _action();
    return;
  }
  if (_choices) {
    const int state = (preferences::GetNumber(_key) + 1) % int(_choices.count);
    preferences::SetNumber(_key, state);
    if (_chosen) {
      _chosen(state);
    }
    return;
  }
  const BOOL on = !preferences::Get(_key);
  preferences::Set(_key, on);
  if (_changed) {
    _changed(on);
  }
}
@end

// A row that UIKit's focus engine leaves alone: with a controller connected it would otherwise move
// a focus of its own over the rows on the direction pad, beside the app's own selection.
@interface MenuRowControl : UIControl
@end

@implementation MenuRowControl
- (BOOL)canBecomeFocused {
  return NO;
}
@end

@implementation MenuList {
  NSArray<MenuRow*>* _rows;
  NSMutableArray<UIControl*>* _controls;
  NSMutableArray<UILabel*>* _values;
  NSInteger _selected;
}

- (instancetype)initWithRows:(NSArray<MenuRow*>*)rows {
  if (!(self = [super initWithFrame:CGRectZero])) {
    return nil;
  }
  _rows = [rows copy];
  _controls = [NSMutableArray array];
  _values = [NSMutableArray array];
  UIStackView* stack = [[UIStackView alloc] init];
  stack.axis = UILayoutConstraintAxisVertical;
  stack.spacing = 6;
  stack.translatesAutoresizingMaskIntoConstraints = NO;
  [self addSubview:stack];
  for (MenuRow* row in rows) {
    UILabel* title = [[UILabel alloc] init];
    title.text = row->_title;
    title.font = [UIFont systemFontOfSize:17 weight:UIFontWeightMedium];
    title.textColor = UIColor.whiteColor;
    UILabel* value = [[UILabel alloc] init];
    value.font = [UIFont systemFontOfSize:17];
    value.textColor = [UIColor colorWithWhite:0.75 alpha:1];
    value.textAlignment = NSTextAlignmentRight;
    UIStackView* line = [[UIStackView alloc] initWithArrangedSubviews:@[ title, value ]];
    line.spacing = 12;
    line.userInteractionEnabled = NO;
    line.translatesAutoresizingMaskIntoConstraints = NO;
    UIControl* control = [[MenuRowControl alloc] init];
    control.tag = NSInteger(_controls.count);
    control.layer.cornerRadius = 9;
    control.isAccessibilityElement = YES;
    control.accessibilityLabel = row->_title;
    control.accessibilityTraits = UIAccessibilityTraitButton;
    [control addTarget:self action:@selector(tapped:) forControlEvents:UIControlEventTouchUpInside];
    [control addSubview:line];
    [NSLayoutConstraint activateConstraints:@[
      [control.heightAnchor constraintEqualToConstant:40],
      [line.leadingAnchor constraintEqualToAnchor:control.leadingAnchor constant:14],
      [line.trailingAnchor constraintEqualToAnchor:control.trailingAnchor constant:-14],
      [line.centerYAnchor constraintEqualToAnchor:control.centerYAnchor],
    ]];
    [stack addArrangedSubview:control];
    [_controls addObject:control];
    [_values addObject:value];
  }
  [NSLayoutConstraint activateConstraints:@[
    [stack.leadingAnchor constraintEqualToAnchor:self.leadingAnchor],
    [stack.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
    [stack.topAnchor constraintEqualToAnchor:self.topAnchor],
    [stack.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
  ]];
  [self show];
  return self;
}

- (void)show {
  for (NSInteger i = 0; i < NSInteger(_rows.count); ++i) {
    NSString* value = [_rows[i] value];
    _values[i].text = value;
    _controls[i].accessibilityValue = value;
    _controls[i].backgroundColor = [UIColor colorWithWhite:1 alpha:i == _selected ? 0.26 : 0.07];
  }
}

// The list is longer than the phone's screen: brings the selected row, and a bit of the next one, into sight.
- (void)revealSelected {
  UIView* parent = self.superview;
  while (parent && ![parent isKindOfClass:UIScrollView.class]) {
    parent = parent.superview;
  }
  if (!parent || _selected >= NSInteger(_controls.count)) {
    return;
  }
  [parent layoutIfNeeded];  // the rows may be new
  UIControl* row = _controls[_selected];
  UIScrollView* scroll = (UIScrollView*)parent;
  if (_selected == 0) {
    // What stands above the first row comes back too.
    [scroll setContentOffset:CGPointMake(0, -scroll.adjustedContentInset.top) animated:YES];
    return;
  }
  [scroll scrollRectToVisible:CGRectInset([scroll convertRect:row.bounds fromView:row], 0, -30) animated:YES];
}

- (void)refresh {
  for (NSInteger i = 0; i < NSInteger(_rows.count); ++i) {
    NSString* value = [_rows[i] value];
    if (value && ![value isEqualToString:_values[i].text]) {
      [self show];
      return;
    }
  }
}

- (void)choose:(NSInteger)index {
  _selected = index;
  [_rows[index] choose];
  [self show];
}

- (void)tapped:(UIControl*)control {
  [self choose:control.tag];
}

- (void)press:(uint32_t)buttons {
  const NSInteger count = NSInteger(_rows.count);
  if (count == 0) {
    return;
  }
  const NSInteger before = _selected;
  if (buttons & controllers::kUp) {
    _selected = (_selected + count - 1) % count;
  }
  if (buttons & controllers::kDown) {
    _selected = (_selected + 1) % count;
  }
  [self show];
  if (_selected != before) {
    [self revealSelected];
  }
  const bool toggle = (buttons & (controllers::kLeft | controllers::kRight)) && _rows[_selected]->_key;
  const bool choose = (buttons & controllers::kAccept) || toggle;
  std::fprintf(stderr, "Menu: %s -> row %ld of %ld \"%s\"%s\n", controllers::PressNames(buttons).c_str(),
               long(_selected + 1), long(count), _rows[_selected]->_title.UTF8String,
               choose ? ", chosen" : _selected != before ? ", selected" : ", nothing to do");
  if (choose) {
    [self choose:_selected];
  }
}
@end

NSArray<MenuRow*>* SettingsRows(bool in_game) {
  // The game reads these when it starts: on the start screen they count for this start already.
  NSString* (^at_start)(NSString*) = ^(NSString* title) {
    return in_game ? [title stringByAppendingString:@" (after restart)"] : title;
  };
  NSMutableArray<MenuRow*>* rows = [NSMutableArray array];
  vibration::SetMode(preferences::GetNumber(preferences::kRumble));  // for the test below
  [rows addObject:[[MenuRow choiceWithTitle:@"Rumble"
                                        key:preferences::kRumble
                                    choices:@[ @"Controller", @"iPhone", @"Both", @"Off" ]]
                      chosen:^(int state) {
                        vibration::SetMode(state);
                        vibration::PlaySample();
                      }
                      note:^NSString*(int state) {
                        if (state == vibration::kController && vibration::ControllerUnsupported()) {
                          return @"not supported by this controller";
                        }
                        if (state == vibration::kBoth && vibration::ControllerUnsupported()) {
                          return @"iPhone only with this controller";
                        }
                        if (state == vibration::kPhone && !vibration::PhoneSupported()) {
                          return @"not supported by this device";
                        }
                        return nil;
                      }]];
  [rows addObject:[MenuRow rowWithTitle:@"Test rumble (strong, medium, weak)"
                                 action:^{ vibration::PlayTest(); }]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Quicker controls")
                                       key:preferences::kQuickControls
                                       off:@"Off"
                                        on:@"On"
                                   changed:nil]];
  [rows addObject:[MenuRow choiceWithTitle:at_start(@"Picture")
                                       key:preferences::kPicture
                                   choices:@[ @"Original aspect ratio", @"Widescreen", @"Stretched" ]]];
  [rows addObject:[MenuRow choiceWithTitle:at_start(@"Camera view")
                                       key:preferences::kView
                                   choices:@[ @"Original", @"Wider", @"Widest" ]]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Minimap")
                                       key:preferences::kLargeMinimap
                                       off:@"Original"
                                        on:@"Large"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Sharper picture")
                                       key:preferences::kSharperPicture
                                       off:@"Off"
                                        on:@"On (MetalFX)"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Faster graphics, rougher edges")
                                       key:preferences::kFasterGraphics
                                       off:@"Off"
                                        on:@"On"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"New shaders")
                                       key:preferences::kBackgroundShaders
                                       off:@"Wait until ready"
                                        on:@"Build while playing"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Longer, faster grapple (mod)")
                                       key:preferences::kLongGrapple
                                       off:@"Off"
                                        on:@"On"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Double ammo")
                                       key:preferences::kDoubleAmmo
                                       off:@"Off"
                                        on:@"On"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Free tether")
                                       key:preferences::kFreeTether
                                       off:@"Off"
                                        on:@"Hold D-pad: down pulls, up cuts"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Faster sprint")
                                       key:preferences::kFastSprint
                                       off:@"Off"
                                        on:@"On"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Faster parachute")
                                       key:preferences::kFastParachute
                                       off:@"Off"
                                        on:@"On"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Sharper steering")
                                       key:preferences::kSharpSteering
                                       off:@"Off"
                                        on:@"On"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Light columns over pickups")
                                       key:preferences::kPickupLights
                                       off:@"Off"
                                        on:@"On"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Red light columns on last targets")
                                       key:preferences::kTargetLights
                                       off:@"Off"
                                        on:@"On"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:at_start(@"Skip intro logos")
                                       key:preferences::kSkipIntros
                                       off:@"Off"
                                        on:@"On"
                                   changed:nil]];
  [rows addObject:[MenuRow toggleWithTitle:@"Performance stats"
                                       key:preferences::kPerformanceDisplay
                                       off:@"Off"
                                        on:@"On"
                                   changed:nil]];
  return rows;
}

void ApplySettings(void) {
  vibration::SetMode(preferences::GetNumber(preferences::kRumble));
  const picture::Shape shape = picture::Current().shape;
  if (const auto set_fill = metal_driver::Function<bool (*)(bool)>("RexMetalSetFillDisplay")) {
    // This makes the driver's picture 16:9 and iOS stretch it. The wide one is filled in by kWholeScreen
    // in metal_options.h.
    set_fill(shape == picture::Shape::kStretched);
    return;
  }
  auto& registry = rex::GetSettingsRegistry();
  constexpr char kLetterbox[] = "gpu.xenos.present_letterbox";
  if (registry.Find(kLetterbox) && !registry.SetText(kLetterbox, shape == picture::Shape::kOriginal ? "true" : "false")) {
    std::fprintf(stderr, "Settings: %s was refused\n", kLetterbox);
  }
}
