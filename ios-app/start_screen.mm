#import "start_screen.h"

#import <GameController/GameController.h>
#import <UIKit/UIKit.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "controllers.h"
#include "disc_check.h"
#import "menu_list.h"
#include "picture.h"

namespace {

constexpr int kFolderDepth = 2;

NSString* Documents() {
  return NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
}

// Every .iso in Documents and up to two folders below it, by name.
void FindImages(NSString* folder, int depth, NSMutableArray<NSString*>* images) {
  NSFileManager* files = NSFileManager.defaultManager;
  NSArray<NSString*>* names = [[files contentsOfDirectoryAtPath:folder error:nil]
      sortedArrayUsingSelector:@selector(compare:)];
  for (NSString* name in names) {
    if ([name hasPrefix:@"."]) {
      continue;
    }
    NSString* path = [folder stringByAppendingPathComponent:name];
    BOOL directory = NO;
    if (![files fileExistsAtPath:path isDirectory:&directory]) {
      continue;
    }
    if (directory) {
      if (depth > 0) {
        FindImages(path, depth - 1, images);
      }
    } else if ([name.pathExtension caseInsensitiveCompare:@"iso"] == NSOrderedSame) {
      [images addObject:path];
    }
  }
}

NSString* Explain(disc_check::Result result) {
  using disc_check::Result;
  switch (result) {
    case Result::kOk:
      return @"";
    case Result::kUnreadable:
      return @"can't be read. Try copying it again.";
    case Result::kNotADisc:
      return @"isn't an Xbox 360 disc image, or hasn't finished copying.";
    case Result::kIncomplete:
      return @"is incomplete. Wait for it to finish copying, or copy it again.";
    case Result::kOtherGame:
      return @"is a different game.";
    case Result::kOtherEdition:
      return @"is a different edition of Just Cause 2. This app only works with the disc that has "
             @"media ID 57290BAA.";
  }
  return @"";
}

UIWindow* MakeWindow(UIViewController* controller) {
  UIWindow* window = nil;
  for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
    if ([scene isKindOfClass:UIWindowScene.class]) {
      window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene*)scene];
      break;
    }
  }
  if (!window) {
    window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
  }
  window.rootViewController = controller;
  [window makeKeyAndVisible];
  return window;
}

// One turn of the main run loop, as SDL does it: scrolling runs in a mode of its own.
void RunLoopOnce() {
  CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.016, true);
  CFRunLoopRunInMode((__bridge CFRunLoopMode)UITrackingRunLoopMode, 0.002, true);
}

UILabel* MakeLabel(UIFont* font, CGFloat white) {
  UILabel* label = [[UILabel alloc] init];
  label.font = font;
  label.textColor = [UIColor colorWithWhite:white alpha:1];
  label.numberOfLines = 0;
  return label;
}

}  // namespace

// A GCEventViewController, whose controllerUserInteractionEnabled is NO unless set: the controller's
// presses then come through GameController only and UIKit (its focus engine, its scroll views) gets
// none of them.
@interface AppScreenController : GCEventViewController
- (void)showViews:(NSArray<UIView*>*)views;
@end

@implementation AppScreenController {
  UIStackView* _stack;
}
- (UIInterfaceOrientationMask)supportedInterfaceOrientations {
  return UIInterfaceOrientationMaskLandscape;
}
- (BOOL)prefersStatusBarHidden { return YES; }

- (void)viewDidLoad {
  [super viewDidLoad];
  self.view.backgroundColor = UIColor.blackColor;
  controllers::KeepPressesFromUIKit(self.view);
  UIScrollView* scroll = [[UIScrollView alloc] init];
  scroll.translatesAutoresizingMaskIntoConstraints = NO;
  [self.view addSubview:scroll];
  _stack = [[UIStackView alloc] init];
  _stack.axis = UILayoutConstraintAxisVertical;
  _stack.spacing = 10;
  _stack.translatesAutoresizingMaskIntoConstraints = NO;
  [scroll addSubview:_stack];
  UILayoutGuide* safe = self.view.safeAreaLayoutGuide;
  UILayoutGuide* content = scroll.contentLayoutGuide;
  UILayoutGuide* frame = scroll.frameLayoutGuide;
  NSLayoutConstraint* width = [_stack.widthAnchor constraintEqualToConstant:600];
  width.priority = UILayoutPriorityDefaultHigh;
  [NSLayoutConstraint activateConstraints:@[
    [scroll.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],
    [scroll.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor],
    [scroll.topAnchor constraintEqualToAnchor:safe.topAnchor],
    [scroll.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor],
    [content.widthAnchor constraintEqualToAnchor:frame.widthAnchor],
    [_stack.topAnchor constraintEqualToAnchor:content.topAnchor constant:14],
    [_stack.bottomAnchor constraintEqualToAnchor:content.bottomAnchor constant:-14],
    [_stack.centerXAnchor constraintEqualToAnchor:content.centerXAnchor],
    [_stack.widthAnchor constraintLessThanOrEqualToAnchor:content.widthAnchor constant:-32],
    width,
  ]];
}

- (void)showViews:(NSArray<UIView*>*)views {
  [self loadViewIfNeeded];
  for (UIView* view in _stack.arrangedSubviews) {
    [view removeFromSuperview];
  }
  for (UIView* view in views) {
    [_stack addArrangedSubview:view];
  }
}
@end

std::string RunStartScreen() {
  AppScreenController* controller = [[AppScreenController alloc] init];
  UIWindow* window = MakeWindow(controller);

  UILabel* title = MakeLabel([UIFont systemFontOfSize:28 weight:UIFontWeightBold], 1);
  UILabel* text = MakeLabel([UIFont systemFontOfSize:15], 0.85);
  UILabel* status = MakeLabel([UIFont systemFontOfSize:14], 0.65);
  __block NSString* image = nil;  // the checked disc image
  __block bool play = false;
  __block bool check = true;
  MenuList* list = nil;

  while (!play) {
    @autoreleasepool {
      if (check) {
        check = false;
        image = nil;
        NSMutableArray<NSString*>* images = [NSMutableArray array];
        FindImages(Documents(), kFolderDepth, images);
        NSMutableString* problems = [NSMutableString string];
        for (NSString* path in images) {
          const auto report = disc_check::Check(path.fileSystemRepresentation);
          std::fprintf(stderr, "Disc image %s: %s, %s\n", path.lastPathComponent.UTF8String,
                       report.result == disc_check::Result::kOk ? "accepted" : "refused",
                       report.detail.c_str());
          if (report.result == disc_check::Result::kOk) {
            image = path;
            break;
          }
          [problems appendFormat:@"\n\n%@ %@", path.lastPathComponent, Explain(report.result)];
        }
        if (images.count == 0) {
          std::fprintf(stderr, "Disc image: none found\n");
        }

        NSMutableArray<MenuRow*>* rows = [NSMutableArray array];
        if (image) {
          title.text = @"Just Cause 2";
          [rows addObject:[MenuRow rowWithTitle:@"Play" action:^{ play = true; }]];
          [rows addObjectsFromArray:SettingsRows(false)];
        } else {
          title.text = images.count == 0 ? @"Disc image not found"
                                         : @"This disc image can't be used";
          text.text = [@"Copy the .iso file from your own Xbox 360 disc of Just Cause 2 into this app's folder. "
                       @"Use the Files app (On My iPhone > Just Cause 2) or file sharing on a computer. "
                       @"The file is about 7.8 GB. When it's finished copying, choose Check again."
              stringByAppendingString:problems];
          [rows addObject:[MenuRow rowWithTitle:@"Check again" action:^{ check = true; }]];
        }
        text.hidden = image != nil;
        list = [[MenuList alloc] initWithRows:rows];
        [controller showViews:@[ title, text, list, status ]];
      }

      RunLoopOnce();

      controllers::Refresh();
      const std::string name = controllers::Name();
      NSString* line = !controllers::IsConnected()
          ? @"No controller connected. You need one to play."
          : [NSString stringWithFormat:@"Controller: %s. To open these settings during the game, hold View and "
                                       @"Menu for a second or double-tap the screen.", name.c_str()];
      if (![status.text isEqualToString:line]) {
        status.text = line;
      }
      [list refresh];
      const uint32_t presses = controllers::TakeMenuPresses();
      if (presses & controllers::kStart) {
        std::fprintf(stderr, "Start screen: Menu -> %s\n", image ? "play" : "check again");
        (image ? play : check) = true;
      } else if (presses) {
        [list press:presses];
      }
    }
  }
  std::fprintf(stderr, "Start: %s\n", image.lastPathComponent.UTF8String);
  picture::SetSafeArea(window.safeAreaInsets.left, window.safeAreaInsets.right);
  window.hidden = YES;
  window.rootViewController = nil;
  return image.fileSystemRepresentation;
}

void RunErrorScreen(const std::string& message, const std::string& log_path) {
  std::fflush(nullptr);
  AppScreenController* controller = [[AppScreenController alloc] init];
  UIWindow* window = MakeWindow(controller);
  UILabel* title = MakeLabel([UIFont systemFontOfSize:26 weight:UIFontWeightBold], 1);
  title.text = @"The game stopped";
  UILabel* text = MakeLabel([UIFont systemFontOfSize:15], 0.85);
  text.text = [NSString stringWithFormat:@"%s\n\nClose the app from the app switcher, then open it again. "
                                         @"The full log is just-cause-2.log in the app's folder.",
                                         message.c_str()];
  UILabel* log = MakeLabel([UIFont monospacedSystemFontOfSize:9 weight:UIFontWeightRegular], 0.65);
  NSData* data = [NSData dataWithContentsOfFile:@(log_path.c_str())];
  if (data) {
    NSString* all = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]
        ?: [[NSString alloc] initWithData:data encoding:NSISOLatin1StringEncoding];
    NSArray<NSString*>* lines = [all componentsSeparatedByString:@"\n"];
    if (lines.count > 30) {
      lines = [lines subarrayWithRange:NSMakeRange(lines.count - 30, 30)];
    }
    log.text = [lines componentsJoinedByString:@"\n"];
  }
  [controller showViews:@[ title, text, log ]];
  while (window) {
    @autoreleasepool {
      RunLoopOnce();
    }
  }
  std::abort();
}
