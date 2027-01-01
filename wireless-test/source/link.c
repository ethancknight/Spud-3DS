#include "link.h"

#include <3ds.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

#define GAME_ID 0x53505544          /* so other games never see this one */
#define CHANNEL 1                   /* a label for our messages, not a radio channel */
#define SHARED 0x4000
#define SCAN_ROOM 0x4000

static const char password[] = "spud wireless test";
static udsBindContext ears;
static bool opened, connected, hosting;
static char problem[96];

static bool failed(const char *what, Result code) {
    snprintf(problem, sizeof problem, "%s (%08lX)", what, (unsigned long)code);
    return false;
}

const char *link_problem(void) { return problem; }

bool link_open(void) {
    if (opened) return true;
    Result code = udsInit(SHARED, NULL);
    if (R_FAILED(code)) return failed("Couldn't start wireless. Is it on?", code);
    return opened = true;
}

void link_leave(void) {
    if (!connected) return;
    if (hosting) udsDestroyNetwork();
    else udsDisconnectNetwork();
    udsUnbind(&ears);
    connected = false;
}

void link_close(void) {
    link_leave();
    if (opened) udsExit();
    opened = false;
}

bool link_host(void) {
    udsNetworkStruct network;
    udsGenerateDefaultNetworkStruct(&network, GAME_ID, 0, 2);
    Result code = udsCreateNetwork(&network, password, sizeof password, &ears, CHANNEL, UDS_DEFAULT_RECVBUFSIZE);
    if (R_FAILED(code)) return failed("Couldn't host.", code);
    return connected = hosting = true;
}

bool link_join(bool *joined) {
    *joined = false;
    void *room = calloc(1, SCAN_ROOM);
    if (!room) return failed("Out of memory.", 0);
    udsNetworkScanInfo *found = NULL;
    size_t count = 0;
    Result code = udsScanBeacons(room, SCAN_ROOM, &found, &count, GAME_ID, 0, NULL, false);
    free(room);
    if (R_FAILED(code)) {
        free(found);
        return failed("Couldn't look for the other 3DS.", code);
    }
    for (size_t i = 0; i < count && !*joined; i++) {
        if (found[i].network.total_nodes >= found[i].network.max_nodes) continue;
        /* This can fail for no good reason. The next look tries it again. */
        code = udsConnectNetwork(&found[i].network, password, sizeof password, &ears, UDS_BROADCAST_NETWORKNODEID,
                                 UDSCONTYPE_Client, CHANNEL, UDS_DEFAULT_RECVBUFSIZE);
        *joined = R_SUCCEEDED(code);
    }
    free(found);
    if (*joined) {
        connected = true;
        hosting = false;
    }
    return true;
}

bool link_there(void) {
    udsConnectionStatus status;
    return connected && R_SUCCEEDED(udsGetConnectionStatus(&status)) && status.total_nodes == 2;
}

bool link_send(const void *data, size_t size) {
    Result code = udsSendTo(hosting ? 2 : UDS_HOST_NETWORKNODEID, CHANNEL, UDS_SENDFLAG_Default, data, size);
    return !UDS_CHECK_SENDTO_FATALERROR(code) || failed("Couldn't send.", code);
}

size_t link_receive(void *data, size_t room) {
    size_t size = 0;
    u16 from = 0;
    return R_SUCCEEDED(udsPullPacket(&ears, data, room, &size, &from)) ? size : 0;
}

int link_channel(void) {
    u8 channel = 0;
    return R_SUCCEEDED(udsGetChannel(&channel)) ? channel : 0;
}
