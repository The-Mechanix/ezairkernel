#ifndef AIR_GAME_SEARCH_H
#define AIR_GAME_SEARCH_H

/* Select a game in the open SD directory (installed = 0) or the current
   installed NOR list (installed = 1). Returns its original browser row,
   including SD folder rows, or -1 if dismissed. */
int AirSearchGames(int installed);

#endif
