#include <assert.h>
#include <stdio.h>
/* Only the fields mp_bottom_css reads. */
enum { VS_MODE = 0, TRAINING_MODE = 0x17 };
typedef struct { unsigned char team, p_kind, costume, sel_icon; } CSSDoor;
typedef struct {
    int match_type;
    struct { struct {
        struct { unsigned char is_teams; } rules;
        struct { unsigned char color; } players[6];
    } start; } vs;
} CSSData;
static struct { CSSDoor doors[4]; } mnCharSel_803F0DFC;
static struct { unsigned char char_kind; } icons[25];
static CSSData css, *mnCharSel_804D6CB0 = &css;
static unsigned char mnCharSel_804D6CF5;
#include "bottom_css_function.inc"

static void card(unsigned slot, unsigned kind, unsigned character,
                 unsigned costume, unsigned accent)
{
    unsigned v = mp_bottom_css(slot);
    assert((v & 255) == kind);
    assert(((v >> 8) & 255) == character);
    assert(((v >> 16) & 255) == costume);
    assert(v >> 24 == accent);
}
int main(void)
{
    CSSDoor* doors = mnCharSel_803F0DFC.doors;
    icons[5].char_kind = 2;
    icons[6].char_kind = 13;
    mnCharSel_804D6CF5 = 4;
    doors[0] = (CSSDoor){ .team = 0, .p_kind = 0, .costume = 0, .sel_icon = 5 };
    doors[1] = (CSSDoor){ .team = 1, .p_kind = 1, .costume = 3, .sel_icon = 6 };
    doors[2] = (CSSDoor){ .team = 2, .p_kind = 1, .costume = 0, .sel_icon = 5 };
    doors[3] = (CSSDoor){ .team = 0, .p_kind = 3, .costume = 0, .sel_icon = 25 };
    css.match_type = VS_MODE;
    css.vs.start.players[0].color = 1;
    css.vs.start.players[1].color = 2;
    css.vs.start.players[2].color = 3;

    /* Free-for-all: the costume chosen at the door, the port's accent. */
    card(0, 0, 2, 0, 0);
    card(1, 1, 13, 3, 1);
    card(2, 1, 2, 0, 2);
    card(3, 3, 255, 0, 3);

    /* Teams: the team's costume and accent. */
    css.vs.start.rules.is_teams = 1;
    card(0, 0, 2, 1, 0);
    card(1, 1, 13, 2, 1);
    card(2, 1, 2, 3, 3);

    /* Turning teams off brings the chosen costumes back. */
    css.vs.start.rules.is_teams = 0;
    card(0, 0, 2, 0, 0);
    card(1, 1, 13, 3, 1);

    /* One-player and Training doors ignore a leftover team setting. */
    css.vs.start.rules.is_teams = 1;
    mnCharSel_804D6CF5 = 1;
    assert((mp_bottom_css(0) >> 16 & 255) == 0);
    assert(mp_bottom_css(1) == 3);
    css.match_type = TRAINING_MODE;
    card(0, 0, 2, 0, 0);
    card(1, 1, 13, 3, 1);
    assert(mp_bottom_css(2) == 3);
    puts("character select cards: costumes and accents passed");
}
