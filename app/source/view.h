#ifndef VIEW_H
#define VIEW_H

#include "app.h"

void view_top(const App *app);
void view_bottom(const App *app, float fps);

/* view_world.c */
void view_world(const Game *game, float zoom);
void view_menu(const Pack *pack, int character, float time);

#endif
