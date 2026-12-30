/* The HOME Menu shortcut (spud.cia). It holds no part of the game: it asks
   Luma3DS to open spud.3dsx from the SD card, and closes. So it stays the same
   however often the game changes, as long as the game stays at this place: */
#define GAME "sdmc:/3ds/spud/spud.3dsx"

#include <3ds.h>

#include <string.h>

/* All it does is start something else, so it needs very little memory. */
u32 __ctru_heap_size = 2 * 1024 * 1024, __ctru_linear_heap_size = 4 * 1024 * 1024;

/* Luma3DS opens a .3dsx in the place of one title, normally the Homebrew
   Launcher. You can change which in Luma's menu, and it keeps the choice here. */
#define USUAL_TITLE 0x000400000D921E00ULL
#define LUMA_TITLE (*(volatile u64 *)(OS_SHAREDCFG_VADDR + 0x808))

/* The messages are pictures, made by build.py: one bit per dot, 400 x 240. */
extern const u8 no_game[], no_launcher[], no_answer[];

static void explain(const u8 *picture) {
    gfxInitDefault();
    for (int frame = 0; aptMainLoop(); frame++) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) break;
        if (frame < 2) {        /* once for each of the two screen buffers */
            u8 *screen = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
            for (int x = 0; x < 400; x++)       /* the screen is stored on its side */
                for (int y = 0; y < 240; y++) memset(screen + (x * 240 + 239 - y) * 3, picture[y * 50 + x / 8] >> (7 - x % 8) & 1 ? 255 : 24, 3);
        }
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
    gfxExit();
}

static bool installed(u64 title, FS_MediaType *where) {
    const FS_MediaType places[] = {MEDIATYPE_SD, MEDIATYPE_NAND};
    for (int i = 0; i < 2; i++) {
        AM_TitleEntry entry;
        if (R_SUCCEEDED(AM_GetTitleInfo(places[i], 1, &title, &entry))) { *where = places[i]; return true; }
    }
    return false;
}

static bool on_card(const char *path) {
    Handle file;
    if (R_FAILED(FSUSER_OpenFileDirectly(&file, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, ""), fsMakePath(PATH_ASCII, path), FS_OPEN_READ, 0))) return false;
    FSFILE_Close(file);
    return true;
}

static bool find_title(u64 *title, FS_MediaType *where) {
    if (R_FAILED(amInit())) { *title = USUAL_TITLE; *where = MEDIATYPE_SD; return true; }
    *title = LUMA_TITLE;
    bool found = (*title >> 48) == 4 && installed(*title, where);
    if (!found) found = installed(*title = USUAL_TITLE, where);
    amExit();
    return found;
}

static Result tell(Handle luma, u32 command, u32 slot, const void *data, u32 size) {
    u32 *words = getThreadCommandBuffer();
    words[0] = IPC_MakeHeader(command, 0, 2);
    words[1] = IPC_Desc_StaticBuffer(size, slot);
    words[2] = (u32)data;
    Result result = svcSendSyncRequest(luma);
    return R_FAILED(result) ? result : (Result)words[1];
}

/* What to open next, and the words it's started with. "home" makes the game
   return to the HOME Menu when you exit, not to the Homebrew Launcher. */
static bool choose_game(void) {
    static char path[0x400];
    static union { u32 count; char bytes[0x400]; } words;
    Handle luma;
    strcpy(path, GAME + 5);
    words.count = 2;
    strcpy(words.bytes + 4, GAME);
    strcpy(words.bytes + 4 + sizeof GAME, "home");
    if (R_FAILED(svcConnectToPort(&luma, "hb:ldr"))) return false;
    bool ok = R_SUCCEEDED(tell(luma, 2, 0, path, sizeof path)) && R_SUCCEEDED(tell(luma, 3, 1, &words, sizeof words));
    svcCloseHandle(luma);
    return ok;
}

int main(void) {
    u64 title;
    FS_MediaType where;
    if (!on_card(GAME + 5)) explain(no_game);
    else if (!find_title(&title, &where)) explain(no_launcher);
    else if (!choose_game()) explain(no_answer);
    else aptSetChainloader(title, where);       /* happens once this program closes */
    return 0;
}
