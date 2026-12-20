/* Private to the C17 Arrange commands. Only complete two-record buffers
   can supply the two decoded bytes following the nine-character name. */
#ifndef CREATOR_ARRANGE_NAME_H
#define CREATOR_ARRANGE_NAME_H

enum { arrange_name_bytes = 12 };
void write_arrange_name_records(unsigned char name[static arrange_name_bytes]);

#endif
