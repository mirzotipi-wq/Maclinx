/*
 * Original public-contract probe for the Maclinx guest. Compile without ARC.
 * Contract references and build/run instructions are in README.md.
 */
#import <Foundation/NSAutoreleasePool.h>
#import <Foundation/NSException.h>
#import <Foundation/NSObject.h>
#import <Foundation/NSString.h>
#import <objc/runtime.h>

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#if __has_feature(objc_arc)
#error "This probe requires -fno-objc-arc to test explicit ownership."
#endif

static unsigned assertions;
static unsigned failures;

static void check(int condition, const char *name)
{
    ++assertions;
    if (!condition)
        ++failures;
    printf("%s %s\n", condition ? "PASS" : "FAIL", name);
}

/* These names are fixed ASCII probe identifiers, never unescaped user input. */
static void class_event(const char *name, int registered)
{
    printf("MACLINX_EVENT {\"version\":1,\"event\":\"objc_class\","
           "\"name\":\"%s\",\"registered\":%s}\n",
           name, registered ? "true" : "false");
}

static void selector_event(const char *className, const char *selector, int available)
{
    printf("MACLINX_EVENT {\"version\":1,\"event\":\"objc_selector\","
           "\"class\":\"%s\",\"selector\":\"%s\",\"available\":%s}\n",
           className, selector, available ? "true" : "false");
}

@protocol MXRuntimeContract <NSObject>
- (NSInteger)contractMarker;
@end

@interface MXRuntimeProbe : NSObject <MXRuntimeContract>
@end

@implementation MXRuntimeProbe
- (NSInteger)contractMarker
{
    return 37;
}
@end

@interface MXRuntimeProbe (ContractCategory)
- (NSInteger)categoryMarker;
@end

@implementation MXRuntimeProbe (ContractCategory)
- (NSInteger)categoryMarker
{
    return 91;
}
@end

static NSInteger dynamic_marker(id receiver, SEL selector)
{
    (void)receiver;
    (void)selector;
    return 53;
}

static void test_registration_and_dispatch(void)
{
    Class registered = objc_getClass("MXRuntimeProbe");
    class_event("MXRuntimeProbe", registered != Nil);
    check(registered != Nil && registered == [MXRuntimeProbe class],
          "objc.class.image_registration");
    check(objc_getClass("MXRuntimeAbsentClass") == Nil,
          "objc.class.missing_lookup");

    MXRuntimeProbe *instance = [[MXRuntimeProbe alloc] init];
    check(instance != nil, "objc.instance.allocation");
    Method categoryMethod = class_getInstanceMethod(registered, @selector(categoryMarker));
    int categoryAvailable = instance != nil &&
        [instance respondsToSelector:@selector(categoryMarker)] && categoryMethod != NULL;
    selector_event("MXRuntimeProbe", "categoryMarker", categoryAvailable);
    check(categoryAvailable, "objc.category.runtime_and_object_lookup");
    check(categoryAvailable && [instance categoryMarker] == 91,
          "objc.category.message_dispatch");
    check(instance != nil && [instance contractMarker] == 37,
          "objc.method.message_dispatch");
    SEL absent = sel_registerName("maclinxAbsentSelector");
    check(absent != NULL && instance != nil &&
          ![instance respondsToSelector:absent] &&
          class_getInstanceMethod(registered, absent) == NULL,
          "objc.selector.missing_lookup");

    Protocol *contract = objc_getProtocol("MXRuntimeContract");
    check(contract != nil, "objc.protocol.registration");
    check(contract != nil && class_conformsToProtocol(registered, contract),
          "objc.protocol.runtime_adoption");
    check(contract != nil && [instance conformsToProtocol:contract],
          "objc.protocol.object_adoption");
    check(contract != nil && !class_conformsToProtocol([NSObject class], contract),
          "objc.protocol.unrelated_class");

    Class dynamic = objc_allocateClassPair(registered, "MXRuntimeDynamic", 0);
    check(dynamic != Nil, "objc.class.dynamic_allocation");
    if (dynamic != Nil) {
        Method original = class_getInstanceMethod(registered, @selector(contractMarker));
        const char *encoding = original == NULL ? NULL : method_getTypeEncoding(original);
        BOOL added = encoding != NULL && class_addMethod(dynamic, @selector(contractMarker),
                                                       (IMP)dynamic_marker, encoding);
        check(added, "objc.class.dynamic_method_addition");
        objc_registerClassPair(dynamic);
        class_event("MXRuntimeDynamic", objc_getClass("MXRuntimeDynamic") == dynamic);
        check(objc_getClass("MXRuntimeDynamic") == dynamic,
              "objc.class.dynamic_registration");
        MXRuntimeProbe *dynamicInstance = [[dynamic alloc] init];
        check(dynamicInstance != nil && object_getClass(dynamicInstance) == dynamic,
              "objc.class.dynamic_instance_identity");
        selector_event("MXRuntimeDynamic", "contractMarker",
                       dynamicInstance != nil &&
                       [dynamicInstance respondsToSelector:@selector(contractMarker)]);
        check(added && dynamicInstance != nil && [dynamicInstance contractMarker] == 53,
              "objc.class.dynamic_override_dispatch");
        check(dynamicInstance != nil && [dynamicInstance categoryMarker] == 91,
              "objc.category.inherited_dispatch");
        Class duplicate = objc_allocateClassPair(registered, "MXRuntimeDynamic", 0);
        check(duplicate == Nil, "objc.class.duplicate_name_rejected");
        if (duplicate != Nil && duplicate != dynamic)
            objc_disposeClassPair(duplicate);
        [dynamicInstance release];
        /* The registered class stays valid until process exit. */
    }
    [instance release];
}

@interface MXTrackedObject : NSObject {
    unsigned *destroyed;
}
- (instancetype)initWithCounter:(unsigned *)counter;
@end

@implementation MXTrackedObject
- (instancetype)initWithCounter:(unsigned *)counter
{
    self = [super init];
    if (self != nil)
        destroyed = counter;
    return self;
}
- (void)dealloc
{
    ++*destroyed;
    [super dealloc];
}
@end

/* Static counters stay valid even if a broken pool releases an object late. */
static unsigned innerDestroyed;
static unsigned outerDestroyed;
static unsigned retainedDestroyed;

static void test_autorelease_lifetime(void)
{
    NSAutoreleasePool *outer = [[NSAutoreleasePool alloc] init];
    check(outer != nil, "objc.autorelease.outer_pool_allocation");
    MXTrackedObject *outerObject = [[[MXTrackedObject alloc]
        initWithCounter:&outerDestroyed] autorelease];
    NSAutoreleasePool *inner = [[NSAutoreleasePool alloc] init];
    check(inner != nil, "objc.autorelease.inner_pool_allocation");
    MXTrackedObject *innerObject = [[[MXTrackedObject alloc]
        initWithCounter:&innerDestroyed] autorelease];
    MXTrackedObject *survivor = [[[[MXTrackedObject alloc]
        initWithCounter:&retainedDestroyed] autorelease] retain];
    check(outerObject != nil && innerObject != nil && survivor != nil,
          "objc.autorelease.tracked_allocations");
    check(innerDestroyed == 0 && outerDestroyed == 0 && retainedDestroyed == 0,
          "objc.autorelease.alive_before_drain");
    [inner drain];
    check(innerDestroyed == 1, "objc.autorelease.inner_drain_releases");
    check(outerDestroyed == 0, "objc.autorelease.outer_scope_preserved");
    check(retainedDestroyed == 0, "objc.autorelease.retained_object_survives");
    /* Avoid messaging an object if the preceding contract already failed. */
    if (retainedDestroyed == 0)
        [survivor release];
    check(retainedDestroyed == 1, "objc.autorelease.last_release_destroys");
    [outer drain];
    check(outerDestroyed == 1 && innerDestroyed == 1 && retainedDestroyed == 1,
          "objc.autorelease.each_object_destroyed_once");
}

static void test_exceptions(void)
{
    NSException *expected = [[NSException alloc] initWithName:@"MXContractException"
        reason:@"original synthetic runtime probe" userInfo:nil];
    check(expected != nil, "objc.exception.allocation");
    unsigned path = 0;
    @try {
        @try {
            path = 1;
            [expected raise];
            check(0, "objc.exception.raise_does_not_return");
        } @catch (NSException *caught) {
            path = path * 10 + 2;
            check(caught == expected, "objc.exception.catch_identity");
            check([[caught name] isEqualToString:@"MXContractException"] &&
                  [[caught reason] isEqualToString:@"original synthetic runtime probe"],
                  "objc.exception.name_and_reason");
            @throw;
        } @finally {
            path = path * 10 + 3;
        }
    } @catch (NSException *caughtAgain) {
        path = path * 10 + 4;
        check(caughtAgain == expected, "objc.exception.rethrow_identity");
    } @finally {
        path = path * 10 + 5;
    }
    check(path == 12345, "objc.exception.catch_finally_order");
    BOOL normalFinally = NO;
    @try {
        check(1, "objc.exception.normal_path_entered");
    } @finally {
        normalFinally = YES;
    }
    check(normalFinally, "objc.exception.finally_without_throw");
    [expected release];
}

enum { WorkerCount = 2, Iterations = 256 };
typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t condition;
    pthread_key_t key;
    unsigned ready;
    int released;
    unsigned counter;
} ThreadGroup;

typedef struct {
    ThreadGroup *group;
    unsigned logicalID;
    int initiallyNull;
    int keptOwnValue;
    unsigned destructorCalls;
} Worker;

static void require_pthread(int error, const char *operation)
{
    if (error == 0)
        return;
    printf("FAIL pthread.%s error=%d\n", operation, error);
    fprintf(stderr, "pthread_%s failed with error %d\n", operation, error);
    /* Continuing after synchronization failure could strand other workers. */
    exit(EXIT_FAILURE);
}

static struct timespec deadline(void)
{
    struct timespec result;
    if (clock_gettime(CLOCK_REALTIME, &result) != 0) {
        printf("FAIL pthread.deadline_clock error=%d\n", errno);
        exit(EXIT_FAILURE);
    }
    result.tv_sec += 10;
    return result;
}

static void wait_for_condition(ThreadGroup *group, const struct timespec *until)
{
    int error = pthread_cond_timedwait(&group->condition, &group->mutex, until);
    if (error == ETIMEDOUT) {
        puts("MACLINX_EVENT {\"version\":1,\"event\":\"timeout\","
             "\"scope\":\"objc-contracts-pthread-condition\",\"timeout_ns\":10000000000}");
        puts("FAIL pthread.condition_deadline possible_hang");
        exit(EXIT_FAILURE);
    }
    require_pthread(error, "cond_timedwait");
}

static void tls_destructor(void *value)
{
    Worker *worker = value;
    /* A failing TLS implementation can send two destructors the same value. */
    __atomic_add_fetch(&worker->destructorCalls, 1, __ATOMIC_RELAXED);
}

static void *worker_main(void *argument)
{
    Worker *worker = argument;
    ThreadGroup *group = worker->group;
    printf("MACLINX_EVENT {\"version\":1,\"event\":\"thread_start\","
           "\"thread_id\":%u,\"name\":\"objc-contract-worker\"}\n", worker->logicalID);
    worker->initiallyNull = pthread_getspecific(group->key) == NULL;
    require_pthread(pthread_setspecific(group->key, worker), "setspecific");
    struct timespec until = deadline();
    require_pthread(pthread_mutex_lock(&group->mutex), "mutex_lock");
    ++group->ready;
    require_pthread(pthread_cond_broadcast(&group->condition), "cond_broadcast");
    while (!group->released)
        wait_for_condition(group, &until);
    require_pthread(pthread_mutex_unlock(&group->mutex), "mutex_unlock");

    worker->keptOwnValue = 1;
    for (unsigned iteration = 0; iteration < Iterations; ++iteration) {
        if (pthread_getspecific(group->key) != worker)
            worker->keptOwnValue = 0;
        require_pthread(pthread_mutex_lock(&group->mutex), "mutex_lock");
        ++group->counter;
        require_pthread(pthread_mutex_unlock(&group->mutex), "mutex_unlock");
    }
    /* Returning triggers the registered TLS destructor before join completes. */
    return worker;
}

static void test_pthreads(void)
{
    ThreadGroup group = {0};
    Worker workers[WorkerCount] = {0};
    Worker mainValue = {0};
    pthread_t threads[WorkerCount];
    require_pthread(pthread_mutex_init(&group.mutex, NULL), "mutex_init");
    require_pthread(pthread_cond_init(&group.condition, NULL), "cond_init");
    require_pthread(pthread_key_create(&group.key, tls_destructor), "key_create");
    check(pthread_getspecific(group.key) == NULL, "pthread.tls.new_key_is_null");
    require_pthread(pthread_setspecific(group.key, &mainValue), "setspecific");
    for (unsigned index = 0; index < WorkerCount; ++index) {
        workers[index].group = &group;
        workers[index].logicalID = index + 1;
        require_pthread(pthread_create(&threads[index], NULL, worker_main, &workers[index]),
                        "create");
    }

    struct timespec until = deadline();
    require_pthread(pthread_mutex_lock(&group.mutex), "mutex_lock");
    while (group.ready != WorkerCount)
        wait_for_condition(&group, &until);
    /* Both workers installed a value before either checks its own TLS slot. */
    group.released = 1;
    require_pthread(pthread_cond_broadcast(&group.condition), "cond_broadcast");
    require_pthread(pthread_mutex_unlock(&group.mutex), "mutex_unlock");

    for (unsigned index = 0; index < WorkerCount; ++index) {
        void *result = NULL;
        require_pthread(pthread_join(threads[index], &result), "join");
        printf("MACLINX_EVENT {\"version\":1,\"event\":\"thread_exit\","
               "\"thread_id\":%u,\"name\":\"objc-contract-worker\"}\n", index + 1);
        char name[80];
        snprintf(name, sizeof(name), "pthread.worker%u.join_result", index + 1);
        check(result == &workers[index], name);
        snprintf(name, sizeof(name), "pthread.worker%u.initial_tls_null", index + 1);
        check(workers[index].initiallyNull, name);
        snprintf(name, sizeof(name), "pthread.worker%u.tls_isolation", index + 1);
        check(workers[index].keptOwnValue, name);
        snprintf(name, sizeof(name), "pthread.worker%u.destructor_once", index + 1);
        check(__atomic_load_n(&workers[index].destructorCalls, __ATOMIC_RELAXED) == 1, name);
    }
    check(group.counter == WorkerCount * Iterations, "pthread.mutex.protected_counter");
    check(pthread_getspecific(group.key) == &mainValue, "pthread.tls.main_value_preserved");
    require_pthread(pthread_setspecific(group.key, NULL), "setspecific");
    check(pthread_getspecific(group.key) == NULL, "pthread.tls.explicit_clear");
    require_pthread(pthread_key_delete(group.key), "key_delete");
    check(mainValue.destructorCalls == 0, "pthread.tls.clear_and_delete_do_not_destroy");
    require_pthread(pthread_cond_destroy(&group.condition), "cond_destroy");
    require_pthread(pthread_mutex_destroy(&group.mutex), "mutex_destroy");
}

int main(void)
{
    /* Keep completed assertions observable if the guest later stops progressing. */
    setvbuf(stdout, NULL, _IONBF, 0);
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    check(pool != nil, "objc.autorelease.process_pool_allocation");
    @try {
        test_registration_and_dispatch();
        test_autorelease_lifetime();
        test_exceptions();
        test_pthreads();
    } @catch (id unexpected) {
        (void)unexpected;
        check(0, "objc.unexpected_exception");
    }
    [pool drain];
    printf("%s runtime-objc assertions=%u failures=%u\n",
           failures == 0 ? "PASS" : "FAIL", assertions, failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
