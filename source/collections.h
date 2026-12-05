#ifndef AIR_COLLECTIONS_H
#define AIR_COLLECTIONS_H

/* All indices refer to the currently scanned NOR list. */
int AirCollectionsPick(int recent);
int AirFavoriteToggle(unsigned index); /* 1 added, 0 removed, negative on error */
int AirRecentRecord(unsigned index);   /* best effort once save preparation succeeds */
int AirCollectionsForgetPage(unsigned page);
int AirCollectionsForgetAll(void);

#endif
