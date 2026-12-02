/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original public-contract probe using C function callbacks, not copied tests.
 * https://developer.apple.com/documentation/dispatch/dispatch_queue_create
 * https://developer.apple.com/documentation/dispatch/dispatch_group_wait
 * https://developer.apple.com/documentation/dispatch/dispatch_semaphore_wait
 * https://developer.apple.com/documentation/dispatch/dispatch_barrier_async_f
 * https://developer.apple.com/documentation/dispatch/dispatch_queue_set_specific
 * https://developer.apple.com/documentation/dispatch/dispatch_set_finalizer_f
 * https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/pthread_key_create.3.html
 */
#include <dispatch/dispatch.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static unsigned checks;

static void watchdog(int signal_number)
{
    (void)signal_number;
    static const char message[] = "{\"schema_version\":1,\"probe\":\"dispatch_contracts\",\"status\":\"FAIL\",\"check\":\"watchdog_timeout\"}\n";
    (void)write(STDOUT_FILENO, message, sizeof(message) - 1);
    _exit(124);
}

static void equal(const char *check, long actual, long expected)
{
    if (actual != expected) {
        printf("{\"schema_version\":1,\"probe\":\"dispatch_contracts\",\"status\":\"FAIL\","
               "\"check\":\"%s\",\"actual\":%ld,\"expected\":%ld}\n", check, actual, expected);
        exit(1);
    }
    ++checks;
}

static dispatch_time_t deadline(void)
{
    return dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC);
}

static void groups_and_semaphores(void)
{
    dispatch_group_t group = dispatch_group_create();
    dispatch_semaphore_t semaphore = dispatch_semaphore_create(1);
    equal("group_created", group != NULL, 1);
    equal("semaphore_created", semaphore != NULL, 1);
    equal("empty_group", dispatch_group_wait(group, DISPATCH_TIME_NOW), 0);
    dispatch_group_enter(group);
    equal("entered_group_times_out", dispatch_group_wait(group, DISPATCH_TIME_NOW) != 0, 1);
    dispatch_group_leave(group);
    equal("group_completes_after_leave", dispatch_group_wait(group, deadline()), 0);
    dispatch_group_enter(group);
    dispatch_group_leave(group);
    equal("group_reusable", dispatch_group_wait(group, DISPATCH_TIME_NOW), 0);
    equal("consume_initial_semaphore_count", dispatch_semaphore_wait(semaphore, DISPATCH_TIME_NOW), 0);
    equal("empty_semaphore_times_out", dispatch_semaphore_wait(semaphore, DISPATCH_TIME_NOW) != 0, 1);
    dispatch_semaphore_signal(semaphore);
    equal("signal_restores_count", dispatch_semaphore_wait(semaphore, deadline()), 0);
    dispatch_semaphore_signal(semaphore);
    dispatch_release(semaphore);
    dispatch_release(group);
}

struct serial_state { unsigned next, errors; };
struct serial_item { struct serial_state *state; unsigned index; };
static char queue_key;

static void serial_work(void *context)
{
    struct serial_item *item = context;
    if (item->state->next != item->index || dispatch_get_specific(&queue_key) != item->state)
        ++item->state->errors;
    ++item->state->next;
}

static void serial_queue(void)
{
    dispatch_queue_t queue = dispatch_queue_create("org.maclinx.contract.serial", DISPATCH_QUEUE_SERIAL);
    dispatch_group_t group = dispatch_group_create();
    equal("serial_queue_created", queue != NULL, 1);
    equal("serial_group_created", group != NULL, 1);
    struct serial_state state = {0};
    struct serial_item items[32];
    dispatch_queue_set_specific(queue, &queue_key, &state, NULL);
    equal("queue_specific_lookup", dispatch_queue_get_specific(queue, &queue_key) == &state, 1);
    equal("specific_does_not_leak_to_main", dispatch_get_specific(&queue_key) == NULL, 1);
    for (unsigned index = 0; index < 32; ++index) {
        items[index] = (struct serial_item){&state, index};
        dispatch_group_async_f(group, queue, &items[index], serial_work);
    }
    equal("serial_group_completion", dispatch_group_wait(group, deadline()), 0);
    equal("serial_all_items", state.next, 32);
    equal("serial_order_and_context", state.errors, 0);
    dispatch_queue_set_specific(queue, &queue_key, NULL, NULL);
    equal("queue_specific_removed", dispatch_queue_get_specific(queue, &queue_key) == NULL, 1);
    dispatch_release(group);
    dispatch_release(queue);
}

struct barrier_state { unsigned before, barrier, after, errors; dispatch_group_t group; };

static void before_barrier(void *context)
{
    struct barrier_state *state = context;
    __atomic_add_fetch(&state->before, 1, __ATOMIC_SEQ_CST);
}

static void at_barrier(void *context)
{
    struct barrier_state *state = context;
    if (__atomic_load_n(&state->before, __ATOMIC_SEQ_CST) != 16)
        __atomic_add_fetch(&state->errors, 1, __ATOMIC_SEQ_CST);
    __atomic_store_n(&state->barrier, 1, __ATOMIC_SEQ_CST);
    dispatch_group_leave(state->group);
}

static void after_barrier(void *context)
{
    struct barrier_state *state = context;
    if (__atomic_load_n(&state->barrier, __ATOMIC_SEQ_CST) != 1)
        __atomic_add_fetch(&state->errors, 1, __ATOMIC_SEQ_CST);
    __atomic_add_fetch(&state->after, 1, __ATOMIC_SEQ_CST);
}

static void concurrent_barrier(void)
{
    dispatch_queue_t queue = dispatch_queue_create("org.maclinx.contract.concurrent", DISPATCH_QUEUE_CONCURRENT);
    dispatch_group_t group = dispatch_group_create();
    equal("concurrent_queue_created", queue != NULL, 1);
    equal("concurrent_group_created", group != NULL, 1);
    struct barrier_state state = {.group = group};
    for (unsigned index = 0; index < 16; ++index)
        dispatch_group_async_f(group, queue, &state, before_barrier);
    dispatch_group_enter(group);
    dispatch_barrier_async_f(queue, &state, at_barrier);
    for (unsigned index = 0; index < 16; ++index)
        dispatch_group_async_f(group, queue, &state, after_barrier);
    equal("concurrent_group_completion", dispatch_group_wait(group, deadline()), 0);
    equal("after_barrier_all_items", __atomic_load_n(&state.after, __ATOMIC_SEQ_CST), 16);
    equal("barrier_order", __atomic_load_n(&state.errors, __ATOMIC_SEQ_CST), 0);
    dispatch_release(group);
    dispatch_release(queue);
}

struct tls_state {
    pthread_key_t key;
    dispatch_semaphore_t ready, proceed;
    unsigned errors, destructors;
};

static void tls_destructor(void *context)
{
    struct tls_state *state = context;
    __atomic_add_fetch(&state->destructors, 1, __ATOMIC_SEQ_CST);
}

static void *tls_worker(void *context)
{
    struct tls_state *state = context;
    if (pthread_getspecific(state->key) != NULL || pthread_setspecific(state->key, state) != 0)
        __atomic_add_fetch(&state->errors, 1, __ATOMIC_SEQ_CST);
    dispatch_semaphore_signal(state->ready);
    if (dispatch_semaphore_wait(state->proceed, deadline()) != 0 || pthread_getspecific(state->key) != state)
        __atomic_add_fetch(&state->errors, 1, __ATOMIC_SEQ_CST);
    return context;
}

static void thread_specific_storage(void)
{
    struct tls_state states[2] = {0};
    pthread_key_t key;
    pthread_t threads[2];
    int main_value = 7;
    equal("tls_key_create", pthread_key_create(&key, tls_destructor), 0);
    equal("tls_main_initially_null", pthread_getspecific(key) == NULL, 1);
    equal("tls_main_set", pthread_setspecific(key, &main_value), 0);
    for (unsigned index = 0; index < 2; ++index) {
        states[index].key = key;
        states[index].ready = dispatch_semaphore_create(0);
        states[index].proceed = dispatch_semaphore_create(0);
        equal("tls_semaphores_created", states[index].ready != NULL && states[index].proceed != NULL, 1);
        equal("tls_thread_create", pthread_create(&threads[index], NULL, tls_worker, &states[index]), 0);
    }
    for (unsigned index = 0; index < 2; ++index)
        equal("tls_worker_ready", dispatch_semaphore_wait(states[index].ready, deadline()), 0);
    equal("tls_main_isolated", pthread_getspecific(key) == &main_value, 1);
    for (unsigned index = 0; index < 2; ++index)
        dispatch_semaphore_signal(states[index].proceed);
    for (unsigned index = 0; index < 2; ++index) {
        void *returned = NULL;
        /* pthread_join has no portable timeout; the process watchdog bounds it. */
        equal("tls_thread_join", pthread_join(threads[index], &returned), 0);
        equal("tls_thread_result", returned == &states[index], 1);
        equal("tls_identity_errors", __atomic_load_n(&states[index].errors, __ATOMIC_SEQ_CST), 0);
        equal("tls_destructor_once", __atomic_load_n(&states[index].destructors, __ATOMIC_SEQ_CST), 1);
        dispatch_release(states[index].ready);
        dispatch_release(states[index].proceed);
    }
    equal("tls_clear_main", pthread_setspecific(key, NULL), 0);
    equal("tls_key_delete", pthread_key_delete(key), 0);
}

struct lifetime_state {
    unsigned completed, errors;
    dispatch_semaphore_t started, proceed, finalized;
};

static void lifetime_work(void *context)
{
    struct lifetime_state *state = context;
    dispatch_semaphore_signal(state->started);
    long result = dispatch_semaphore_wait(state->proceed, deadline());
    /* A timeout must terminate the probe, not let the work finish before release. */
    if (result != 0)
        equal("lifetime_callback_proceed", result, 0);
    __atomic_store_n(&state->completed, 1, __ATOMIC_SEQ_CST);
}

static void lifetime_finalizer(void *context)
{
    struct lifetime_state *state = context;
    dispatch_semaphore_t finalized = state->finalized;
    if (__atomic_load_n(&state->completed, __ATOMIC_SEQ_CST) != 1)
        __atomic_add_fetch(&state->errors, 1, __ATOMIC_SEQ_CST);
    /* Do not access the stack context after publishing finalization. */
    dispatch_semaphore_signal(finalized);
    dispatch_release(finalized);
}

static void queue_lifetime(void)
{
    struct lifetime_state state = {
        .started = dispatch_semaphore_create(0),
        .proceed = dispatch_semaphore_create(0),
        .finalized = dispatch_semaphore_create(0)
    };
    dispatch_queue_t queue = dispatch_queue_create("org.maclinx.contract.lifetime", DISPATCH_QUEUE_SERIAL);
    equal("lifetime_objects_created", queue != NULL && state.started != NULL &&
          state.proceed != NULL && state.finalized != NULL, 1);
    /* The finalizer owns a reference until its signal call has returned. */
    dispatch_retain(state.finalized);
    dispatch_set_context(queue, &state);
    dispatch_set_finalizer_f(queue, lifetime_finalizer);
    dispatch_async_f(queue, &state, lifetime_work);
    equal("lifetime_callback_started", dispatch_semaphore_wait(state.started, deadline()), 0);
    equal("work_outstanding_at_final_release", __atomic_load_n(&state.completed, __ATOMIC_SEQ_CST), 0);
    dispatch_release(queue);
    /* Only the external owner opens the gate, after its final queue release. */
    dispatch_semaphore_signal(state.proceed);
    equal("finalizer_called_after_release", dispatch_semaphore_wait(state.finalized, deadline()), 0);
    equal("pending_work_retained_queue", __atomic_load_n(&state.errors, __ATOMIC_SEQ_CST), 0);
    equal("lifetime_work_completed", __atomic_load_n(&state.completed, __ATOMIC_SEQ_CST), 1);
    dispatch_release(state.started);
    dispatch_release(state.proceed);
    dispatch_release(state.finalized);
}

int main(void)
{
    if (signal(SIGALRM, watchdog) == SIG_ERR)
        equal("install_watchdog", 1, 0);
    alarm(30);
    groups_and_semaphores();
    serial_queue();
    concurrent_barrier();
    thread_specific_storage();
    queue_lifetime();
    alarm(0);
    printf("{\"schema_version\":1,\"probe\":\"dispatch_contracts\",\"status\":\"PASS\",\"checks\":%u}\n", checks);
    return 0;
}
