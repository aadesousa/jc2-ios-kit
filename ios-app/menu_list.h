// A short list of choices for the app's own screens, worked by controller or by touch.
#pragma once

#import <UIKit/UIKit.h>

@interface MenuRow : NSObject
// A row that does something.
+ (instancetype)rowWithTitle:(NSString*)title action:(void (^)(void))action;
// A row with two states, whose names are shown on the right. It remembers its state under `key`.
+ (instancetype)toggleWithTitle:(NSString*)title
                            key:(NSString*)key
                            off:(NSString*)off
                             on:(NSString*)on
                        changed:(void (^)(BOOL on))changed;
// A row with several states, one after the other. It keeps the number of its state under `key`.
+ (instancetype)choiceWithTitle:(NSString*)title key:(NSString*)key choices:(NSArray<NSString*>*)choices;
// For such a row: what to do after a choice, and a few words to show behind the state, or nil.
- (instancetype)chosen:(void (^)(int state))chosen note:(NSString* (^)(int state))note;
@end

@interface MenuList : UIView
- (instancetype)initWithRows:(NSArray<MenuRow*>*)rows;
// Buttons that went down, as controllers::MenuButton. Up and down select, A, left and right choose.
- (void)press:(uint32_t)buttons;
// Shows states and notes that changed by themselves. Main thread, once a frame.
- (void)refresh;
@end

// The settings, for the start screen and for the game.
NSArray<MenuRow*>* SettingsRows(bool in_game);

// Gives the running game the settings it can change while it runs.
void ApplySettings(void);
