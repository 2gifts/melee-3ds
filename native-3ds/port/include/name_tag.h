#ifndef MP_NAME_TAG_H
#define MP_NAME_TAG_H
/* The remembered name tag (port/engine/name_tag.c), called from the game's
 * sources (tools/gameplay_mods.py, tools/group_edits/group_css.py). */
struct CSSData;
void mp_name_tag_mode(void);                    /* a game mode begins */
void mp_name_tag_css(struct CSSData* css);      /* a character select opens */
void mp_name_tag_css_exit(int back);             /* it closes; back: by holding B */
void mp_name_tag_picked(int tag);               /* chosen on it; 0x78 for none */
void mp_name_tag_played(int human, int tag);    /* a match sets up a player */
int mp_name_tag_restore(int human, int tag);    /* the tag to put back on this player's door, or -1 */
int mp_name_tag_offer(void);                    /* the tag the character select about to open gives its player, or 0x78 */
int mp_name_tag_index(const unsigned char* tag); /* this save's index of a tag's 8 bytes, or 0x78 */
void mp_name_tag_deleted(int tag);              /* before the name goes */
void mp_name_tag_erased(void);                  /* all data erased */
#endif
