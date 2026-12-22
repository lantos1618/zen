// C entry trampoline for the program's Zen actor_main.
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct zen_record_Address { int32_t field_id; } Address;
typedef struct zen_record_Mailbox { int32_t field_reader; Address field_address; } Mailbox;
typedef struct zen_record_Actor { Mailbox field_inbox; Address field_parent; size_t field_kind, field_argument; } Actor;

extern void zen_actor_main(Actor);
extern void zen_mailbox_close(Mailbox);

static void *run(void *argument) {
    const Actor actor = *(Actor *)argument;
    free(argument);
    zen_actor_main(actor);
    zen_mailbox_close(actor.field_inbox);
    return NULL;
}

bool zen_start_actor(Mailbox inbox, Address parent, size_t kind, size_t argument) {
    pthread_attr_t attrs;
    if (pthread_attr_init(&attrs)) return false;
    Actor *start = malloc(sizeof *start);
    pthread_t thread;
    bool ok = false;
    if (start && !pthread_attr_setdetachstate(&attrs, PTHREAD_CREATE_DETACHED)) {
        *start = (Actor){inbox, parent, kind, argument};
        ok = pthread_create(&thread, &attrs, run, start) == 0;
    }
    pthread_attr_destroy(&attrs);
    if (!ok) free(start);
    return ok;
}
