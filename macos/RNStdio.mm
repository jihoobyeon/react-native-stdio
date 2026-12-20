#import "RNStdio.h"
#import <AppKit/AppKit.h>
#import <React/RCTBridgeModule.h>
#import <signal.h>

@interface StdioProc : NSObject
@property (nonatomic, strong) NSTask *task;
@property (nonatomic, strong) NSPipe *inPipe;
@property (nonatomic, strong) NSPipe *outPipe;
@property (nonatomic, strong) NSPipe *errPipe;
@property (nonatomic, strong) dispatch_queue_t writeQueue; // stdin 쓰기 순서 보장용 직렬 큐
@property (nonatomic, assign) BOOL stdinClosed;
@property (nonatomic, strong) NSMutableArray<dispatch_block_t> *killWaiters;
@end

@implementation StdioProc
@end

@implementation RNStdio { NSMutableDictionary<NSNumber *, StdioProc *> *_procs; }

- (instancetype)init
{
  if ((self = [super init])) {
    _procs = [NSMutableDictionary new];
    signal(SIGPIPE, SIG_IGN); // 죽은 서버에 쓸 때 앱이 죽지 않도록
    [[NSNotificationCenter defaultCenter] addObserver:self
                                             selector:@selector(terminateAll)
                                                 name:NSApplicationWillTerminateNotification
                                               object:nil];
  }
  return self;
}

// JS 리로드 / 모듈 해제 시 호출돼요 (Fast Refresh 중 고아 프로세스 방지)
- (void)invalidate
{
  [self terminateAll];
}

- (void)dealloc
{
  [[NSNotificationCenter defaultCenter] removeObserver:self];
}

- (void)terminateAll
{
  NSArray<StdioProc *> *all;
  @synchronized(self) { all = _procs.allValues; }
  for (StdioProc *p in all) {
    if (p.task.isRunning) [p.task terminate];
  }
}

// ───────── 도우미 ─────────
- (StdioProc *)procForId:(double)processId
{
  @synchronized(self) { return _procs[@((NSInteger)processId)]; }
}

// 실행 파일 경로 해석: 경로 구분자가 있으면 그대로, 없으면 PATH에서 탐색
- (NSString *)resolveCommand:(NSString *)command env:(NSDictionary *)env cwd:(NSString *)cwd
{
  NSFileManager *fm = NSFileManager.defaultManager;
  if ([command containsString:@"/"]) {
    NSString *path = command.isAbsolutePath || cwd.length == 0
        ? command : [cwd stringByAppendingPathComponent:command];
    return [fm isExecutableFileAtPath:path] ? path : nil;
  }
  NSMutableArray<NSString *> *dirs = [NSMutableArray new];
  NSString *pathVar = env[@"PATH"];
  if (pathVar.length) [dirs addObjectsFromArray:[pathVar componentsSeparatedByString:@":"]];
  // GUI 앱은 셸 PATH를 못 받는 경우가 많아서 흔한 설치 위치를 보충해요
  [dirs addObjectsFromArray:@[@"/opt/homebrew/bin", @"/usr/local/bin", @"/usr/bin", @"/bin"]];
  for (NSString *dir in dirs) {
    if (dir.length == 0) continue;
    NSString *candidate = [dir stringByAppendingPathComponent:command];
    if ([fm isExecutableFileAtPath:candidate]) return candidate;
  }
  return nil;
}

// ───────── Spec 메서드 ─────────
- (void)startProcess:(double)processId
             command:(NSString *)command
                args:(NSArray *)args
                 cwd:(NSString *)cwd
                 env:(NSString *)envJson
             resolve:(RCTPromiseResolveBlock)resolve
              reject:(RCTPromiseRejectBlock)reject
{
  NSNumber *key = @((NSInteger)processId);
  NSInteger pid = key.integerValue;

  @synchronized(self) {
    if (_procs[key]) { reject(@"E_DUPLICATE_ID", @"process id already in use", nil); return; }
  }

  // 환경 변수: 부모 환경에 병합
  NSMutableDictionary *env = [NSProcessInfo.processInfo.environment mutableCopy];
  if (envJson.length) {
    id obj = [NSJSONSerialization JSONObjectWithData:[envJson dataUsingEncoding:NSUTF8StringEncoding]
                                             options:0 error:nil];
    if ([obj isKindOfClass:NSDictionary.class]) {
      for (id k in (NSDictionary *)obj) env[k] = [NSString stringWithFormat:@"%@", obj[k]];
    }
  }

  NSString *exe = [self resolveCommand:command env:env cwd:cwd];
  if (!exe) {
    reject(@"E_NOT_FOUND", [NSString stringWithFormat:@"command not found: %@", command], nil);
    return;
  }

  StdioProc *p = [StdioProc new];
  p.task = [NSTask new];
  p.inPipe = [NSPipe pipe];
  p.outPipe = [NSPipe pipe];
  p.errPipe = [NSPipe pipe];
  p.writeQueue = dispatch_queue_create("stdio.write", DISPATCH_QUEUE_SERIAL);
  p.killWaiters = [NSMutableArray new];

  p.task.executableURL = [NSURL fileURLWithPath:exe];
  p.task.arguments = args;
  p.task.environment = env;
  if (cwd.length) p.task.currentDirectoryURL = [NSURL fileURLWithPath:cwd];
  p.task.standardInput = p.inPipe;
  p.task.standardOutput = p.outPipe;
  p.task.standardError = p.errPipe;

  // stdout EOF, stderr EOF, 프로세스 종료, 세 가지가 모두 끝나야 onExit를 보내요
  // (남은 출력이 onExit보다 먼저 JS에 전달되도록)
  dispatch_group_t group = dispatch_group_create();
  dispatch_group_enter(group);
  dispatch_group_enter(group);
  dispatch_group_enter(group);

  __weak RNStdio *weakSelf = self;

  __block BOOL outDone = NO;
  p.outPipe.fileHandleForReading.readabilityHandler = ^(NSFileHandle *h) {
    NSData *data = h.availableData;
    if (data.length == 0) {
      h.readabilityHandler = nil;
      if (!outDone) { outDone = YES; dispatch_group_leave(group); }
      return;
    }
    [weakSelf emitOnStdout:@{@"id": @(pid),
                             @"bytes": [data base64EncodedStringWithOptions:0]}];
  };

  __block BOOL errDone = NO;
  p.errPipe.fileHandleForReading.readabilityHandler = ^(NSFileHandle *h) {
    NSData *data = h.availableData;
    if (data.length == 0) {
      h.readabilityHandler = nil;
      if (!errDone) { errDone = YES; dispatch_group_leave(group); }
      return;
    }
    [weakSelf emitOnStderr:@{@"id": @(pid),
                             @"bytes": [data base64EncodedStringWithOptions:0]}];
  };

  __weak NSTask *weakTask = p.task;
  p.task.terminationHandler = ^(NSTask *t) { dispatch_group_leave(group); };

  dispatch_group_notify(group, dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
    NSTask *t = weakTask;
    int code = t.terminationStatus;
    // 시그널로 종료된 경우는 음수(-시그널 번호)로 보고해요
    if (t.terminationReason == NSTaskTerminationReasonUncaughtSignal) code = -code;

    RNStdio *strongSelf = weakSelf;
    StdioProc *proc;
    if (strongSelf) {
      @synchronized(strongSelf) {
        proc = strongSelf->_procs[key];
        [strongSelf->_procs removeObjectForKey:key];
      }
      [strongSelf emitOnExit:@{@"id": @(pid), @"code": @(code)}];
    }
    NSArray<dispatch_block_t> *waiters;
    @synchronized(proc) { waiters = [proc.killWaiters copy]; [proc.killWaiters removeAllObjects]; }
    for (dispatch_block_t w in waiters) w();
  });

  // 시작 전에 등록해야 즉시 종료되는 경우에도 정리가 맞아요
  @synchronized(self) { _procs[key] = p; }

  NSError *err = nil;
  if (![p.task launchAndReturnError:&err]) {
    @synchronized(self) { [_procs removeObjectForKey:key]; }
    p.outPipe.fileHandleForReading.readabilityHandler = nil;
    p.errPipe.fileHandleForReading.readabilityHandler = nil;
    p.task.terminationHandler = nil; // 시작 실패 시 onExit를 보내지 않아요
    reject(@"E_LAUNCH_FAILED", err.localizedDescription, err);
    return;
  }
  resolve(nil);
}

- (void)writeStdin:(double)processId
             bytes:(NSString *)bytes
           resolve:(RCTPromiseResolveBlock)resolve
            reject:(RCTPromiseRejectBlock)reject
{
  StdioProc *p = [self procForId:processId];
  if (!p) { reject(@"E_NO_PROCESS", @"no such process", nil); return; }
  NSData *data = [[NSData alloc] initWithBase64EncodedString:bytes options:0];
  if (!data) { reject(@"E_BAD_BASE64", @"invalid base64", nil); return; }

  dispatch_async(p.writeQueue, ^{
    if (p.stdinClosed) { reject(@"E_STDIN_CLOSED", @"stdin already closed", nil); return; }
    NSError *err = nil;
    if ([p.inPipe.fileHandleForWriting writeData:data error:&err]) {
      resolve(nil);
    } else {
      reject(@"E_WRITE_FAILED", err.localizedDescription, err);
    }
  });
}

- (void)closeStdin:(double)processId
           resolve:(RCTPromiseResolveBlock)resolve
            reject:(RCTPromiseRejectBlock)reject
{
  StdioProc *p = [self procForId:processId];
  if (!p) { resolve(nil); return; }
  dispatch_async(p.writeQueue, ^{ // 앞선 쓰기가 끝난 뒤에 닫아요
    if (!p.stdinClosed) {
      p.stdinClosed = YES;
      [p.inPipe.fileHandleForWriting closeAndReturnError:nil];
    }
    resolve(nil);
  });
}

- (void)killProcess:(double)processId
            resolve:(RCTPromiseResolveBlock)resolve
             reject:(RCTPromiseRejectBlock)reject
{
  StdioProc *p = [self procForId:processId];
  if (!p || !p.task.isRunning) { resolve(nil); return; }

  dispatch_block_t waiter = [^{ resolve(nil); } copy];
  @synchronized(p) { [p.killWaiters addObject:waiter]; } // 실제 종료 후 resolve
  [p.task terminate]; // SIGTERM

  // 5초 안에 안 죽으면 SIGKILL
  pid_t sysPid = p.task.processIdentifier;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC),
                 dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
    if (p.task.isRunning) kill(sysPid, SIGKILL);
  });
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
