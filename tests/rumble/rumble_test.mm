// The rumble code against a fake controller whose haptics throw, as happened on an iPhone. On a Mac:
//   xcrun clang++ -std=c++20 -fobjc-arc -Itests/rumble -Iios-app tests/rumble/rumble_test.mm ios-app/vibration.mm
//     -framework Foundation -framework GameController -framework CoreHaptics -framework QuartzCore -o rumble_test
#import <UIKit/UIKit.h>
#import <GameController/GameController.h>
#import <CoreHaptics/CoreHaptics.h>
#include "vibration.h"
#include "exception_log.h"
#include <unistd.h>
#include <cstring>
static int starts=0, stops=0, sends=0; static bool dead=false; static NSMutableArray* engines;
static void Boom(const char* w){ if(dead) @throw [NSException exceptionWithName:@"CoreHapticsFake" reason:@(w) userInfo:nil]; }
@interface FP:NSObject @end @implementation FP
-(BOOL)startAtTime:(double)t error:(NSError**)e{Boom("start");++starts;return YES;}
-(BOOL)stopAtTime:(double)t error:(NSError**)e{Boom("stop");++stops;return YES;}
-(BOOL)sendParameters:(NSArray*)p atTime:(double)t error:(NSError**)e{Boom("send");++sends;return YES;}
@end
@interface FE:NSObject @property(copy) void(^stoppedHandler)(NSInteger); @property(copy) void(^resetHandler)(void); @end @implementation FE
-(BOOL)startAndReturnError:(NSError**)e{return YES;}
-(id)createPlayerWithPattern:(id)p error:(NSError**)e{Boom("create");return [FP new];}
-(void)stopWithCompletionHandler:(id)h{Boom("engine stop");}
@end
@interface FH:NSObject @end @implementation FH
-(NSSet*)supportedLocalities{return [NSSet setWithArray:@[GCHapticsLocalityLeftHandle,GCHapticsLocalityRightHandle]];}
-(id)createEngineWithLocality:(id)l{FE* e=[FE new];[engines addObject:e];return e;}
@end
@interface FC:NSObject @end @implementation FC
-(NSString*)vendorName{return @"Fake pad";} -(NSString*)productCategory{return @"Fake";} -(id)haptics{return [FH new];}
@end
static std::terminate_handler prev; static void Runtime(){ std::fprintf(stderr,"runtime report\n"); if(prev) prev(); std::abort(); }
#define W(ms) usleep(ms*1000)
#define CHECK(x) std::fprintf(stderr,"%s %s\n",(x)?"ok  ":"FAIL",#x)
int main(int c,char**v){ @autoreleasepool{
  engines=[NSMutableArray array];
  if(c>1){ exception_log::Install(); if(!strcmp(v[1],"chain")) prev=std::get_terminate(); std::set_terminate(Runtime); exception_log::Install();
    dispatch_async(dispatch_queue_create("q",0),^{ @throw [NSException exceptionWithName:@"Test" reason:@"on purpose" userInfo:nil]; }); W(1000); return 0; }
  vibration::Start(); vibration::SetMode(vibration::kController); vibration::SetAllowed(true);
  vibration::SetController((GCController*)[FC new]); W(50);
  vibration::SetMotors(30000,0); W(50); CHECK(starts==1 && sends==1);
  // the crash seen on an iPhone: the engine stops while it plays, then every call to the player throws
  dead=true; for(FE* e in engines) e.stoppedHandler(1); W(50); CHECK(stops==0);
  dead=false; W(700); CHECK(starts==2);                       // started afresh
  vibration::SetMotors(0,0); W(50); CHECK(stops==1);
  dead=true; for(int i=1;i<40;++i){ vibration::SetMotors(i*100,i*50); W(60);}  // everything throws for a while
  dead=false; int s=starts; vibration::SetMotors(500,500); W(700); CHECK(starts==s);   // given up
  vibration::SetMode(vibration::kOff); vibration::SetMode(vibration::kController); W(100); CHECK(starts==s+2); // choice changed
  int st=stops; [[NSNotificationCenter defaultCenter] postNotificationName:@"deb" object:nil]; CHECK(stops==st+2); // background
  dead=true; vibration::SetController(nil); W(50);
  [[NSNotificationCenter defaultCenter] postNotificationName:@"dba" object:nil]; W(700);
  std::fprintf(stderr,"end reached\n"); } }
