#ifndef AIR_TOOLS_H
#define AIR_TOOLS_H

#define AIR_TOOLS_BOOKMARK (-2)

/* A nonnegative result is a row in the current view. A bookmark supplies
   a directory (256 bytes) and a filename (100 bytes) for a fresh SD scan. */
int AirToolsOpen(int installed, unsigned row, char *directory, char *filename);
void AirToolsMessage(const char *text);
const char *AirErrorText(unsigned error);
void AirRememberError(unsigned error);
void AirDiagnostics(void);

#endif
