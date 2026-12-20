#import "Stdio.h"

@implementation Stdio
- (NSNumber *)multiply:(double)a b:(double)b {
  NSNumber *result = @(a * b);

  return result;
}

- (std::shared_ptr<facebook::react::TurboModule>)getTurboModule:
    (const facebook::react::ObjCTurboModule::InitParams &)params
{
  return std::make_shared<facebook::react::NativeStdioSpecJSI>(params);
}

+ (NSString *)moduleName
{
  return @"Stdio";
}

@end
