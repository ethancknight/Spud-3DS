/* The wireless connection between two 3DS systems. No router is involved. */
#ifndef LINK_H
#define LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Each of these gives false after a problem, and link_problem says which. */
bool link_open(void);
void link_close(void);
bool link_host(void);
/* Looks around once, which takes a moment. *joined says if it found the other 3DS. */
bool link_join(bool *joined);
/* Whether the other 3DS is connected. */
bool link_there(void);
void link_leave(void);
/* A message can get lost. That isn't a problem. */
bool link_send(const void *data, size_t size);
/* The size of the next message, or 0 if there is none. */
size_t link_receive(void *data, size_t room);
int link_channel(void);
const char *link_problem(void);

#endif
