/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original Foundation scheduling contracts. Public sources and limits are in
 * SCHEDULING.md. Compile without ARC; no application-derived fixtures are used.
 */
#import <Foundation/NSArray.h>
#import <Foundation/NSAutoreleasePool.h>
#import <Foundation/NSDate.h>
#import <Foundation/NSDictionary.h>
#import <Foundation/NSException.h>
#import <Foundation/NSLock.h>
#import <Foundation/NSNotification.h>
#import <Foundation/NSNotificationCenter.h>
#import <Foundation/NSOperation.h>
#import <Foundation/NSRunLoop.h>
#import <Foundation/NSString.h>
#import <Foundation/NSTimer.h>
#import <Foundation/NSUserDefaults.h>
#import <Foundation/NSUUID.h>
#import <Foundation/NSValue.h>

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#if __has_feature(objc_arc)
#error "This probe tests explicit ownership and requires -fno-objc-arc."
#endif

static unsigned assertions, failures;

static void check(BOOL condition, const char *name)
{
    ++assertions;
    if (!condition)
        ++failures;
    printf("%s %s\n", condition ? "PASS" : "FAIL", name);
}

static void watchdog(int signal_number)
{
    (void)signal_number;
    static const char message[] =
        "MACLINX_EVENT {\"version\":1,\"event\":\"timeout\",\"scope\":\"foundation-scheduling\",\"timeout_ns\":30000000000}\n"
        "FAIL foundation-scheduling watchdog_timeout\n";
    (void)write(STDOUT_FILENO, message, sizeof(message) - 1);
    _exit(124);
}

static double monotonic_seconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        puts("FAIL foundation-scheduling monotonic_clock_unavailable");
        exit(1);
    }
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

@interface MXScheduleObserver : NSObject {
@public
    NSUInteger calls, wrongThread;
    pthread_t postingThread;
    NSNotification *last;
}
- (void)receive:(NSNotification *)notification;
@end

@implementation MXScheduleObserver
- (instancetype)init
{
    self = [super init];
    if (self)
        postingThread = pthread_self();
    return self;
}
- (void)receive:(NSNotification *)notification
{
    ++calls;
    if (!pthread_equal(postingThread, pthread_self()))
        ++wrongThread;
    NSNotification *saved = [notification retain];
    [last release];
    last = saved;
}
- (void)dealloc
{
    [last release];
    [super dealloc];
}
@end

@interface MXReentrantObserver : NSObject {
@public
    NSNotificationCenter *center;
    NSUInteger outerCalls, innerCalls;
    BOOL inOuter, nestedDelivery;
}
- (void)receive:(NSNotification *)notification;
@end

@implementation MXReentrantObserver
- (void)receive:(NSNotification *)notification
{
    if ([[notification name] isEqualToString:@"MXOuter"]) {
        ++outerCalls;
        if (outerCalls != 1)
            return; /* Keep a removal failure from causing unbounded recursion. */
        inOuter = YES;
        [center removeObserver:self name:@"MXOuter" object:nil];
        [center postNotificationName:@"MXOuter" object:nil];
        [center postNotificationName:@"MXInner" object:self];
        nestedDelivery = inOuter && innerCalls == 1 && nestedDelivery;
        inOuter = NO;
    } else {
        ++innerCalls;
        nestedDelivery = inOuter;
    }
}
@end

struct posting_context {
    NSNotificationCenter *center;
    MXScheduleObserver *observer;
    BOOL completedSynchronously;
};

static void *post_on_worker(void *argument)
{
    struct posting_context *context = argument;
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    context->observer->postingThread = pthread_self();
    [context->center postNotificationName:@"MXWorker" object:nil];
    context->completedSynchronously = context->observer->calls == 1;
    [pool drain];
    return NULL;
}

static void notifications(void)
{
    NSNotificationCenter *center = [[NSNotificationCenter alloc] init];
    NSObject *senderA = [[NSObject alloc] init];
    NSObject *senderB = [[NSObject alloc] init];
    MXScheduleObserver *named = [[MXScheduleObserver alloc] init];
    MXScheduleObserver *sent = [[MXScheduleObserver alloc] init];
    MXScheduleObserver *exact = [[MXScheduleObserver alloc] init];
    BOOL allocated = center && senderA && senderB && named && sent && exact;
    check(allocated, "notification.allocations");
    if (!allocated)
        exit(1);
    [center addObserver:named selector:@selector(receive:) name:@"MXAlpha" object:nil];
    [center addObserver:sent selector:@selector(receive:) name:nil object:senderA];
    [center addObserver:exact selector:@selector(receive:) name:@"MXAlpha" object:senderA];
    NSDictionary *info = [NSDictionary dictionaryWithObject:@"original-payload" forKey:@"marker"];
    [center postNotificationName:@"MXAlpha" object:senderA userInfo:info];
    check(named->calls == 1 && sent->calls == 1 && exact->calls == 1,
          "notification.synchronous_matching_delivery");
    check([exact->last object] == senderA && [[exact->last userInfo] isEqualToDictionary:info] &&
          [[exact->last name] isEqualToString:@"MXAlpha"], "notification.payload");
    [center postNotificationName:@"MXAlpha" object:senderB];
    check(named->calls == 2 && sent->calls == 1 && exact->calls == 1, "notification.sender_filter");
    [center postNotificationName:@"MXBeta" object:senderA];
    check(named->calls == 2 && sent->calls == 2 && exact->calls == 1, "notification.name_filter");
    [center postNotificationName:@"MXAlpha" object:nil];
    check(named->calls == 3 && sent->calls == 2 && exact->calls == 1, "notification.nil_sender");
    [center removeObserver:exact name:@"MXAlpha" object:senderA];
    [center postNotificationName:@"MXAlpha" object:senderA];
    check(exact->calls == 1 && named->calls == 4 && sent->calls == 3, "notification.filtered_removal");
    [center removeObserver:sent];
    [center removeObserver:named];
    [center postNotificationName:@"MXAlpha" object:senderA];
    check(named->calls == 4 && sent->calls == 3 && exact->calls == 1, "notification.complete_removal");
    check(named->wrongThread == 0 && sent->wrongThread == 0 && exact->wrongThread == 0,
          "notification.posting_thread");
    [exact release];
    [sent release];
    [named release];
    /* An explicit unregister permits observer destruction before another post. */
    [center postNotificationName:@"MXAlpha" object:senderA];

    MXReentrantObserver *reentrant = [[MXReentrantObserver alloc] init];
    check(reentrant != nil, "notification.reentrant_allocation");
    if (!reentrant)
        exit(1);
    reentrant->center = center; /* The enclosing test owns the center throughout. */
    [center addObserver:reentrant selector:@selector(receive:) name:@"MXOuter" object:nil];
    [center addObserver:reentrant selector:@selector(receive:) name:@"MXInner" object:reentrant];
    [center postNotificationName:@"MXOuter" object:nil];
    check(reentrant->outerCalls == 1, "notification.remove_self_before_nested_post");
    check(reentrant->innerCalls == 1 && reentrant->nestedDelivery, "notification.reentrant_synchronous_post");
    [center postNotificationName:@"MXOuter" object:nil];
    check(reentrant->outerCalls == 1, "notification.removal_persists_after_callback");
    [center removeObserver:reentrant];
    [reentrant release];

    MXScheduleObserver *workerObserver = [[MXScheduleObserver alloc] init];
    check(workerObserver != nil, "notification.worker_observer_allocation");
    if (!workerObserver)
        exit(1);
    [center addObserver:workerObserver selector:@selector(receive:) name:@"MXWorker" object:nil];
    struct posting_context context = {center, workerObserver, NO};
    pthread_t worker;
    int error = pthread_create(&worker, NULL, post_on_worker, &context);
    check(error == 0, "notification.worker_create");
    if (error == 0) {
        /* The process watchdog bounds this portable join API. */
        error = pthread_join(worker, NULL);
        check(error == 0, "notification.worker_join");
        if (error != 0)
            exit(1); /* Do not free state still potentially used by a worker. */
        check(context.completedSynchronously && workerObserver->wrongThread == 0,
              "notification.delivery_on_posting_not_registration_thread");
    }
    [center removeObserver:workerObserver];
    [workerObserver release];
    [senderB release];
    [senderA release];
    [center release];
}

typedef struct {
    NSUInteger calls, destroyed, wrongThread, wrongInfo, stopAfter;
    pthread_t owner;
} TimerState;

/* Static storage remains valid even if a broken timer releases its target late. */
static TimerState singleState, repeatedState, invalidatedState;

@interface MXTimerReceiver : NSObject {
    TimerState *state;
}
- (instancetype)initWithState:(TimerState *)value;
- (void)tick:(NSTimer *)timer;
@end

@implementation MXTimerReceiver
- (instancetype)initWithState:(TimerState *)value
{
    self = [super init];
    if (self)
        state = value;
    return self;
}
- (void)tick:(NSTimer *)timer
{
    ++state->calls;
    if (!pthread_equal(state->owner, pthread_self()))
        ++state->wrongThread;
    if (![[timer userInfo] isEqual:@"timer-payload"])
        ++state->wrongInfo;
    if (state->stopAfter && state->calls >= state->stopAfter)
        [timer invalidate]; /* No access to self after its final retain may go. */
}
- (void)dealloc
{
    ++state->destroyed;
    [super dealloc];
}
@end

static void pump(NSString *mode, double seconds, TimerState *state, NSUInteger count)
{
    double end = monotonic_seconds() + seconds;
    while (monotonic_seconds() < end && (!state || state->calls < count)) {
        NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
        BOOL ran = [[NSRunLoop currentRunLoop] runMode:mode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        [pool drain];
        if (!ran) {
            struct timespec pause = {0, 1000000};
            (void)nanosleep(&pause, NULL);
        }
    }
}

static NSTimer *make_timer(TimerState *state, BOOL repeats)
{
    state->owner = pthread_self();
    MXTimerReceiver *target = [[MXTimerReceiver alloc] initWithState:state];
    NSTimer *timer = [[NSTimer timerWithTimeInterval:0.01 target:target selector:@selector(tick:)
                                           userInfo:@"timer-payload" repeats:repeats] retain];
    check(target != nil && timer != nil, "timer.allocations");
    if (!target || !timer)
        exit(1);
    [target release];
    check(state->destroyed == 0, "timer.retains_target_until_invalidation");
    if (state->destroyed != 0)
        exit(1); /* Do not schedule a callback to a target already destroyed. */
    return timer;
}

static void timers(void)
{
    NSString *privateMode = @"org.maclinx.contract.timer-mode";
    NSTimer *single = make_timer(&singleState, NO);
    [[NSRunLoop currentRunLoop] addTimer:single forMode:privateMode];
    check([single isValid], "timer.initially_valid");
    pump(NSDefaultRunLoopMode, 0.06, NULL, 0);
    check(singleState.calls == 0, "runloop.timer_mode_isolation");
    pump(privateMode, 3.0, &singleState, 1);
    check(singleState.calls == 1 && ![single isValid], "timer.single_fire_and_automatic_invalidation");
    check(singleState.wrongThread == 0 && singleState.wrongInfo == 0, "timer.callback_thread_and_payload");
    [single invalidate];
    [single release];
    pump(privateMode, 0.06, NULL, 0);
    check(singleState.calls == 1 && singleState.destroyed == 1, "timer.single_cleanup_and_no_refire");

    repeatedState.stopAfter = 2;
    NSTimer *repeated = make_timer(&repeatedState, YES);
    [[NSRunLoop currentRunLoop] addTimer:repeated forMode:NSDefaultRunLoopMode];
    pump(NSDefaultRunLoopMode, 3.0, &repeatedState, 2);
    check(repeatedState.calls == 2 && ![repeated isValid], "timer.repeat_and_invalidate_in_callback");
    [repeated invalidate];
    [repeated release];
    pump(NSDefaultRunLoopMode, 0.06, NULL, 0);
    check(repeatedState.calls == 2 && repeatedState.destroyed == 1, "timer.repeat_cleanup_and_no_refire");

    NSTimer *invalidated = make_timer(&invalidatedState, YES);
    [[NSRunLoop currentRunLoop] addTimer:invalidated forMode:NSDefaultRunLoopMode];
    [invalidated invalidate];
    [invalidated invalidate];
    check(![invalidated isValid], "timer.invalidation_is_permanent");
    [invalidated release];
    pump(NSDefaultRunLoopMode, 0.06, NULL, 0);
    check(invalidatedState.calls == 0 && invalidatedState.destroyed == 1,
          "timer.invalidated_before_run_releases_target_without_firing");
}

enum OperationKind { Prerequisite, Dependent, CanceledBeforeStart, Cooperative };

@interface MXOperationState : NSObject {
@public
    NSCondition *condition;
    NSUInteger mainCalls[4], stage, errors;
    BOOL gateEntered, releaseGate, cancellationObserved;
}
@end

@implementation MXOperationState
- (instancetype)init
{
    self = [super init];
    if (self)
        condition = [[NSCondition alloc] init];
    return self;
}
- (void)dealloc
{
    [condition release];
    [super dealloc];
}
@end

@interface MXContractOperation : NSOperation {
    MXOperationState *state;
    enum OperationKind kind;
}
- (instancetype)initWithState:(MXOperationState *)value kind:(enum OperationKind)valueKind;
@end

@implementation MXContractOperation
- (instancetype)initWithState:(MXOperationState *)value kind:(enum OperationKind)valueKind
{
    self = [super init];
    if (self) {
        state = [value retain];
        kind = valueKind;
    }
    return self;
}
- (void)main
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    [state->condition lock];
    ++state->mainCalls[kind]; /* Do not hide an incorrect call after pre-cancel. */
    if (kind == Prerequisite || kind == Cooperative) {
        state->gateEntered = YES;
        [state->condition broadcast];
        NSDate *until = [NSDate dateWithTimeIntervalSinceNow:3.0];
        while (!state->releaseGate && !(kind == Cooperative && [self isCancelled])) {
            if (![state->condition waitUntilDate:until]) {
                ++state->errors;
                break;
            }
        }
        if (kind == Cooperative)
            state->cancellationObserved = [self isCancelled];
        else
            state->stage = 1;
    } else if (kind == Dependent) {
        if (state->stage != 1 || ![[[self dependencies] objectAtIndex:0] isFinished])
            ++state->errors;
        state->stage = 2;
    }
    [state->condition unlock];
    [pool drain];
}
- (void)dealloc
{
    [state release];
    [super dealloc];
}
@end

static BOOL await_gate(MXOperationState *state)
{
    NSDate *until = [NSDate dateWithTimeIntervalSinceNow:3.0];
    [state->condition lock];
    while (!state->gateEntered) {
        if (![state->condition waitUntilDate:until])
            break;
    }
    BOOL entered = state->gateEntered;
    [state->condition unlock];
    return entered;
}

static void operations(void)
{
    NSOperationQueue *queue = [[NSOperationQueue alloc] init];
    MXOperationState *state = [[MXOperationState alloc] init];
    MXContractOperation *first = [[MXContractOperation alloc] initWithState:state kind:Prerequisite];
    MXContractOperation *second = [[MXContractOperation alloc] initWithState:state kind:Dependent];
    check(queue && state && state->condition && first && second, "operation.allocations");
    if (!queue || !state || !state->condition || !first || !second)
        exit(1);
    [queue setMaxConcurrentOperationCount:2];
    [queue setSuspended:YES];
    [second addDependency:first];
    check(![second isReady] && ![first isFinished], "operation.unfinished_dependency_prevents_readiness");
    [queue addOperations:[NSArray arrayWithObjects:second, first, nil] waitUntilFinished:NO];
    [state->condition lock];
    check(state->mainCalls[Prerequisite] == 0 && state->mainCalls[Dependent] == 0,
          "operation.suspended_queue_does_not_start_work");
    [state->condition unlock];
    [queue setSuspended:NO];
    check(await_gate(state), "operation.prerequisite_started");
    [state->condition lock];
    check(state->mainCalls[Dependent] == 0, "operation.dependent_waits_for_gated_prerequisite");
    state->releaseGate = YES;
    [state->condition broadcast];
    [state->condition unlock];
    /* These APIs lack timeout arguments; the process watchdog bounds them. */
    [second waitUntilFinished];
    [queue waitUntilAllOperationsAreFinished];
    check([first isFinished] && [second isFinished] && ![first isExecuting] && ![second isExecuting],
          "operation.wait_observes_finished_states");
    [state->condition lock];
    check(state->mainCalls[Prerequisite] == 1 && state->mainCalls[Dependent] == 1 &&
          state->stage == 2 && state->errors == 0, "operation.dependency_execution_order");
    [state->condition unlock];
    check([[second dependencies] containsObject:first], "operation.finished_dependency_remains_listed");
    [second release];
    [first release];
    [state release];

    MXOperationState *canceledState = [[MXOperationState alloc] init];
    MXContractOperation *unfinished = [[MXContractOperation alloc] initWithState:canceledState kind:Prerequisite];
    MXContractOperation *canceled = [[MXContractOperation alloc] initWithState:canceledState kind:CanceledBeforeStart];
    check(canceledState && canceledState->condition && unfinished && canceled, "operation.cancel_allocations");
    if (!canceledState || !canceledState->condition || !unfinished || !canceled)
        exit(1);
    [queue setSuspended:YES];
    [canceled addDependency:unfinished];
    [queue addOperation:canceled];
    [canceled cancel];
    check([canceled isCancelled], "operation.cancel_flag");
    [queue setSuspended:NO];
    [canceled waitUntilFinished];
    [queue waitUntilAllOperationsAreFinished];
    check([canceled isFinished] && ![canceled isExecuting] && ![unfinished isFinished],
          "operation.canceled_dependency_is_ignored_for_finishing");
    [canceledState->condition lock];
    check(canceledState->mainCalls[CanceledBeforeStart] == 0,
          "operation.canceled_before_start_does_not_call_main");
    [canceledState->condition unlock];
    [canceled release];
    [unfinished release];
    [canceledState release];

    MXOperationState *runningState = [[MXOperationState alloc] init];
    MXContractOperation *running = [[MXContractOperation alloc] initWithState:runningState kind:Cooperative];
    check(runningState && runningState->condition && running, "operation.cooperative_allocations");
    if (!runningState || !runningState->condition || !running)
        exit(1);
    [queue addOperation:running];
    check(await_gate(runningState), "operation.cooperative_main_started");
    [running cancel];
    [runningState->condition lock];
    [runningState->condition broadcast];
    [runningState->condition unlock];
    [running waitUntilFinished];
    [queue waitUntilAllOperationsAreFinished];
    [runningState->condition lock];
    check(runningState->mainCalls[Cooperative] == 1 && runningState->cancellationObserved &&
          runningState->errors == 0, "operation.executing_work_observes_cancellation");
    [runningState->condition unlock];
    check([running isCancelled] && [running isFinished] && ![running isExecuting],
          "operation.cooperative_finished_state");
    [running release];
    [runningState release];
    [queue release];
}

static void isolated_defaults(void)
{
    NSUserDefaults *defaults = [[NSUserDefaults alloc] init];
    NSString *unique = [[NSUUID UUID] UUIDString];
    check(defaults && [unique length] != 0, "defaults.allocations");
    if (!defaults || ![unique length]) {
        [defaults release];
        return;
    }
    NSString *domain = [@"org.maclinx.contract.scheduling." stringByAppendingString:unique];
    BOOL unused = [defaults persistentDomainForName:domain] == nil;
    check(unused, "defaults.generated_domain_is_unused");
    if (!unused) {
        [defaults release];
        return; /* Never overwrite a preexisting domain, even on a UUID defect. */
    }
    printf("DEFAULTS_DOMAIN %s\n", [domain UTF8String]);
    fflush(stdout); /* Identifies only this test's domain if a watchdog stops it. */
    @try {
        NSDictionary *payload = [NSDictionary dictionaryWithObjectsAndKeys:
            @"original", @"title", [NSNumber numberWithInteger:7], @"count",
            [NSArray arrayWithObjects:@"left", @"right", nil], @"channels", nil];
        [defaults setPersistentDomain:payload forName:domain];
        check([[defaults persistentDomainForName:domain] isEqualToDictionary:payload],
              "defaults.isolated_persistent_domain_roundtrip");
        NSDictionary *replacement = [NSDictionary dictionaryWithObject:@"replacement" forKey:@"title"];
        [defaults setPersistentDomain:replacement forName:domain];
        check([[defaults persistentDomainForName:domain] isEqualToDictionary:replacement],
              "defaults.domain_replacement_removes_previous_keys");
    } @finally {
        [defaults removePersistentDomainForName:domain];
        check([defaults persistentDomainForName:domain] == nil, "defaults.generated_domain_removed");
        [defaults release];
    }
}

int main(void)
{
    if (setvbuf(stdout, NULL, _IONBF, 0) != 0) {
        fputs("FAIL foundation-scheduling stdout_configuration\n", stderr);
        return 1;
    }
    if (signal(SIGALRM, watchdog) == SIG_ERR) {
        puts("FAIL foundation-scheduling watchdog_installation");
        return 1;
    }
    alarm(30);
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    @try {
        notifications();
        timers();
        operations();
        isolated_defaults();
    } @catch (NSException *exception) {
        check(NO, "foundation.scheduling.unexpected_exception");
        const char *name = [[exception name] UTF8String];
        printf("EXCEPTION_NAME %s\n", name ? name : "unknown");
    }
    [pool drain];
    alarm(0);
    printf("%s foundation-scheduling assertions=%u failures=%u\n", failures ? "FAIL" : "PASS", assertions, failures);
    return failures ? 1 : 0;
}
