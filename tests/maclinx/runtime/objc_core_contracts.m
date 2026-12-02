/* Original public-runtime contract probe; see README.md for provenance. */
#include <objc/message.h>
#include <objc/runtime.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static unsigned checks;
static unsigned failures;
static Class initialized_classes[2];
static unsigned initialization_count;
static unsigned initialization_count_at_dispatch;

static int check(int condition, const char *name)
{
    ++checks;
    if (!condition) {
        ++failures;
        fprintf(stderr, "FAIL objc-core.%s\n", name);
    }
    return condition;
}

static void timed_out(int signal_number)
{
    (void)signal_number;
    static const char message[] =
        "{\"schema_version\":1,\"probe\":\"objc_core_contracts\","
        "\"status\":\"FAIL\",\"check\":\"watchdog_timeout\"}\n";
    /* write and _exit avoid stdio state in a signal handler. */
    (void)write(STDERR_FILENO, message, sizeof(message) - 1);
    _exit(1);
}

static int add_seven(id receiver, SEL selector, int value)
{
    (void)receiver;
    (void)selector;
    initialization_count_at_dispatch = initialization_count;
    return value + 7;
}

static int triple(id receiver, SEL selector, int value)
{
    (void)receiver;
    (void)selector;
    return value * 3;
}

static int subtract_five(id receiver, SEL selector, int value)
{
    (void)receiver;
    (void)selector;
    return value - 5;
}

static void initialize_class(id receiver, SEL selector)
{
    (void)selector;
    if (initialization_count < 2)
        initialized_classes[initialization_count] = (Class)receiver;
    ++initialization_count;
}

int main(void)
{
    Class base = Nil;
    Class child = Nil;
    id base_object = nil;
    id child_object = nil;
    const char *base_name = "MXCoreRuntimeContractRoot";
    const char *child_name = "MXCoreRuntimeContractChild";
    const char *protocol_name = "MXCoreRuntimeContractProtocol";
    const char *types = "i@:i";

    if (!check(signal(SIGALRM, timed_out) != SIG_ERR, "watchdog_install"))
        goto finish;
    alarm(10);

    SEL transform = sel_registerName("mxCoreTransform:");
    char same_name[] = "mxCoreTransform:";
    SEL same = sel_registerName(same_name);
    SEL missing = sel_registerName("mxCoreMissing:");
    if (!check(transform != NULL && same != NULL && missing != NULL,
               "selector_registration"))
        goto finish;
    check(transform == same && sel_isEqual(transform, same), "selector_identity");
    check(!sel_isEqual(transform, missing), "distinct_selectors");
    check(strcmp(sel_getName(transform), same_name) == 0, "selector_name");
    check(objc_getClass(base_name) == Nil, "unused_class_name");

    base = objc_allocateClassPair(Nil, base_name, 0);
    if (!check(base != Nil, "allocate_root"))
        goto finish;
    /* This fixture supplies its own class initialization behavior. */
    if (!check(class_addMethod(object_getClass(base), sel_registerName("initialize"),
                               (IMP)initialize_class, "v@:"), "add_class_initializer"))
        goto finish;
    if (!check(class_addMethod(base, transform, (IMP)add_seven, types),
               "add_instance_method"))
        goto finish;
    objc_registerClassPair(base);
    check(objc_getClass(base_name) == base, "registered_root_lookup");
    check(class_getSuperclass(base) == Nil, "root_has_no_superclass");
    check(class_isMetaClass(object_getClass(base)), "root_metaclass");

    Class duplicate = objc_allocateClassPair(Nil, base_name, 0);
    check(duplicate == Nil, "duplicate_class_rejected");
    if (duplicate != Nil)
        objc_disposeClassPair(duplicate);

    child = objc_allocateClassPair(base, child_name, 0);
    if (!check(child != Nil, "allocate_subclass"))
        goto finish;
    objc_registerClassPair(child);
    check(objc_getClass(child_name) == child, "registered_subclass_lookup");
    check(class_getSuperclass(child) == base, "subclass_superclass");
    base_object = class_createInstance(base, 0);
    child_object = class_createInstance(child, 0);
    if (!check(base_object != nil && child_object != nil, "instance_allocation"))
        goto finish;
    check(object_getClass(base_object) == base && object_getClass(child_object) == child,
          "instance_classes");

    /*
     * The first message must target the child: its dispatch must initialize
     * both classes, with the base first. Setup and identity checks above use
     * only C runtime calls; the initializer records receivers without messages.
     * Public contract: https://developer.apple.com/documentation/objectivec/nsobject-swift.class/initialize()
     */
    check(initialization_count == 0, "initialize_deferred_until_first_message");
    /* The cast matches the installed method's return and argument types. */
    int (*send_transform)(id, SEL, int) = (int (*)(id, SEL, int))objc_msgSend;
    check(send_transform(child_object, transform, 23) == 30, "inherited_dispatch");
    check(initialization_count_at_dispatch == 2,
          "both_classes_initialized_before_first_method_body");
    check(initialization_count == 2 && initialized_classes[0] == base &&
          initialized_classes[1] == child, "superclass_initialized_before_subclass");
    check(send_transform(base_object, transform, 23) == 30, "root_dispatch");
    check(class_getInstanceMethod(child, transform) != NULL, "inherited_method_lookup");
    check(class_getInstanceMethod(child, missing) == NULL, "missing_method_lookup");
    check(!class_addMethod(base, transform, (IMP)triple, types),
          "duplicate_method_rejected");
    check(send_transform(base_object, transform, 23) == 30,
          "rejected_add_preserves_method");

    IMP previous = class_replaceMethod(base, transform, (IMP)triple, types);
    check(previous == (IMP)add_seven, "replacement_returns_previous_implementation");
    check(send_transform(base_object, transform, 23) == 69, "replacement_dispatch");
    check(send_transform(child_object, transform, 23) == 69,
          "replacement_reaches_existing_subclass_instance");
    if (check(class_addMethod(child, transform, (IMP)subtract_five, types),
              "add_subclass_override")) {
        check(send_transform(child_object, transform, 23) == 18, "override_dispatch");
        check(send_transform(base_object, transform, 23) == 69, "override_preserves_root");
        previous = class_replaceMethod(child, transform, (IMP)add_seven, types);
        check(previous == (IMP)subtract_five, "override_replacement_returns_previous");
        check(send_transform(child_object, transform, 23) == 30,
              "override_replacement_dispatch");
    }
    check(initialization_count == 2, "initialize_once_per_class");

    Protocol *protocol = objc_allocateProtocol(protocol_name);
    if (check(protocol != nil, "allocate_protocol")) {
        protocol_addMethodDescription(protocol, transform, types, YES, YES);
        objc_registerProtocol(protocol);
        check(objc_getProtocol(protocol_name) == protocol, "registered_protocol_lookup");
        struct objc_method_description description =
            protocol_getMethodDescription(protocol, transform, YES, YES);
        check(description.name == transform && description.types != NULL,
              "protocol_required_instance_method");
        check(!class_conformsToProtocol(base, protocol), "unadopted_protocol");
        check(class_addProtocol(child, protocol), "adopt_protocol");
        check(class_conformsToProtocol(child, protocol), "adopted_protocol");
        check(!class_conformsToProtocol(base, protocol), "adoption_preserves_superclass");
        check(!class_addProtocol(child, protocol), "duplicate_adoption_rejected");
        /* Registered protocols have process lifetime; there is no dispose API. */
    }

finish:
    /* Dispose instances before their dynamically allocated class pairs. */
    if (child_object != nil)
        check(object_dispose(child_object) == nil, "dispose_subclass_instance");
    if (base_object != nil)
        check(object_dispose(base_object) == nil, "dispose_root_instance");
    if (child != Nil)
        objc_disposeClassPair(child);
    if (base != Nil)
        objc_disposeClassPair(base);
    alarm(0);
    printf("{\"schema_version\":1,\"probe\":\"objc_core_contracts\","
           "\"status\":\"%s\",\"checks\":%u,\"failures\":%u}\n",
           failures == 0 ? "PASS" : "FAIL", checks, failures);
    return failures == 0 ? 0 : 1;
}
