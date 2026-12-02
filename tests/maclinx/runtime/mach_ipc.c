/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original public-contract probe; no application or binary fixtures.
 * Contracts: https://developer.apple.com/documentation/kernel/mach
 * https://www.gnu.org/software/hurd/gnumach-doc/mach.html
 * These calls exercise this process's own rights and bounded inline messages.
 */
#include <mach/mach.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static unsigned checks;

static void watchdog(int signal_number)
{
    (void)signal_number;
    static const char message[] = "{\"schema_version\":1,\"probe\":\"mach_ipc\",\"status\":\"FAIL\",\"check\":\"watchdog_timeout\"}\n";
    (void)write(STDOUT_FILENO, message, sizeof(message) - 1);
    _exit(124);
}

static void equal(const char *check, long actual, long expected)
{
    if (actual != expected) {
        printf("{\"schema_version\":1,\"probe\":\"mach_ipc\",\"status\":\"FAIL\","
               "\"check\":\"%s\",\"actual\":%ld,\"expected\":%ld}\n", check, actual, expected);
        exit(1);
    }
    ++checks;
}

struct inline_message {
    mach_msg_header_t header;
    uint32_t sequence;
    unsigned char payload[12];
};

int main(void)
{
    if (signal(SIGALRM, watchdog) == SIG_ERR)
        equal("install_watchdog", 1, 0);
    alarm(30);

    mach_port_t port = MACH_PORT_NULL;
    mach_port_urefs_t references = 0;
    mach_port_type_t type = 0;
    equal("allocate_receive", mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port), KERN_SUCCESS);
    equal("allocated_name_valid", MACH_PORT_VALID(port), 1);
    equal("receive_refs", mach_port_get_refs(mach_task_self(), port, MACH_PORT_RIGHT_RECEIVE, &references), KERN_SUCCESS);
    equal("receive_refs_one", references, 1);
    equal("make_send", mach_port_insert_right(mach_task_self(), port, port, MACH_MSG_TYPE_MAKE_SEND), KERN_SUCCESS);

    const unsigned char payload[12] = {0, 17, 34, 51, 68, 85, 102, 119, 136, 153, 170, 255};
    for (uint32_t sequence = 0; sequence < 3; ++sequence) {
        struct inline_message message = {0};
        message.header.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
        message.header.msgh_size = sizeof(message);
        message.header.msgh_remote_port = port;
        message.header.msgh_id = 0x4d430100 + (mach_msg_id_t)sequence;
        message.sequence = sequence;
        memcpy(message.payload, payload, sizeof(payload));
        equal("bounded_send", mach_msg(&message.header, MACH_SEND_MSG | MACH_SEND_TIMEOUT,
              sizeof(message), 0, MACH_PORT_NULL, 1000, MACH_PORT_NULL), MACH_MSG_SUCCESS);
    }

    equal("copy_send_refs", mach_port_get_refs(mach_task_self(), port, MACH_PORT_RIGHT_SEND, &references), KERN_SUCCESS);
    equal("copy_send_preserves_one_reference", references, 1);
    for (uint32_t sequence = 0; sequence < 3; ++sequence) {
        /* Receive storage includes the public maximum trailer, not just payload. */
        struct {
            struct inline_message message;
            mach_msg_max_trailer_t trailer;
        } received = {0};
        equal("bounded_receive", mach_msg(&received.message.header, MACH_RCV_MSG | MACH_RCV_TIMEOUT,
              0, sizeof(received), port, 1000, MACH_PORT_NULL), MACH_MSG_SUCCESS);
        equal("received_size", received.message.header.msgh_size, sizeof(received.message));
        equal("received_destination", received.message.header.msgh_local_port, port);
        equal("no_reply_right", received.message.header.msgh_remote_port, MACH_PORT_NULL);
        equal("message_identifier", received.message.header.msgh_id, 0x4d430100 + sequence);
        equal("fifo_sequence", received.message.sequence, sequence);
        equal("inline_payload", memcmp(received.message.payload, payload, sizeof(payload)), 0);
    }

    struct {
        mach_msg_header_t header;
        mach_msg_max_trailer_t trailer;
    } empty = {0};
    equal("empty_receive_timeout", mach_msg(&empty.header, MACH_RCV_MSG | MACH_RCV_TIMEOUT,
          0, sizeof(empty), port, 0, MACH_PORT_NULL), MACH_RCV_TIMED_OUT);

    /* Removing the receive right destroys the port, retaining a dead-name right. */
    equal("remove_receive", mach_port_mod_refs(mach_task_self(), port, MACH_PORT_RIGHT_RECEIVE, -1), KERN_SUCCESS);
    equal("dead_name_type", mach_port_type(mach_task_self(), port, &type), KERN_SUCCESS);
    equal("became_dead_name", (type & MACH_PORT_TYPE_DEAD_NAME) != 0, 1);
    equal("no_live_send_or_receive", type & (MACH_PORT_TYPE_SEND | MACH_PORT_TYPE_RECEIVE), 0);
    equal("dead_name_refs", mach_port_get_refs(mach_task_self(), port, MACH_PORT_RIGHT_DEAD_NAME, &references), KERN_SUCCESS);
    equal("dead_name_refs_one", references, 1);
    equal("deallocate_dead_name", mach_port_deallocate(mach_task_self(), port), KERN_SUCCESS);
    equal("released_name_is_invalid", mach_port_type(mach_task_self(), port, &type), KERN_INVALID_NAME);

    mach_port_t disposable = MACH_PORT_NULL;
    equal("allocate_disposable", mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &disposable), KERN_SUCCESS);
    equal("destroy_disposable", mach_port_destroy(mach_task_self(), disposable), KERN_SUCCESS);
    equal("destroyed_name_is_invalid", mach_port_type(mach_task_self(), disposable, &type), KERN_INVALID_NAME);
    alarm(0);
    printf("{\"schema_version\":1,\"probe\":\"mach_ipc\",\"status\":\"PASS\",\"checks\":%u}\n", checks);
    return 0;
}
