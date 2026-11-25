#include "../port/3ds/bottom.h"
#include "../port/3ds/name_entry_queue.h"
#include "../port/3ds/slippi/slippi_ui.h"
#include "bottom_screen_stubs.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static struct { unsigned before[8];uint16_t pixels[320*240];unsigned after[8]; } image;
static void write_image(const char* name){
    for(int i=0;i<8;++i)assert(image.before[i]==0xdeadbeef&&image.after[i]==0xdeadbeef);
    char path[200];snprintf(path,sizeof(path),"build/bottom-host-%s.rgb565",name);
    FILE* f=fopen(path,"wb");assert(f);assert(fwrite(image.pixels,1,sizeof(image.pixels),f)==sizeof(image.pixels));fclose(f);
}
static void save(const char* name,const MPBottomState* state,int fps,int guide){
    mp_bottom_draw(image.pixels,state,60,fps,0,0,guide);write_image(name);
}
/* The name entry's keyboard: every key can be touched, and is the key the
 * engine expects; the footer is left alone. */
static void name_entry(const unsigned char* font){
    MPNameEntryState n={0};unsigned seen[MP_NAME_KEY_OK+1]={0};
    n.open=1;n.mode=2;n.hovered=MP_NAME_KEY_OK;n.cursor=1;n.mode_glyph[0]=40;n.mode_glyph[1]=120;
    n.name[0]=10;for(unsigned i=1;i<4;++i)n.name[i]=MP_NAME_GLYPH_NONE;
    for(unsigned i=0;i<MP_NAME_KEYS;++i)n.keys[i]=i+1;
    n.keys[0]=MP_NAME_GLYPH_SPACE;n.keys[1]=MP_NAME_GLYPH_NONE;
    mp_bottom_name_entry(image.pixels,&n,font,60,1,0,0);write_image("name-entry");
    for(unsigned y=0;y<240;++y)for(unsigned x=0;x<320;++x){
        int key=mp_bottom_name_entry_touch(&n,x,y);
        if(key==MP_NAME_REQUEST_NONE)continue;
        assert(key>=0&&key<=MP_NAME_KEY_OK&&y<214);++seen[key];}
    for(unsigned key=0;key<=MP_NAME_KEY_OK;++key)assert(key==0x38?!seen[key]:seen[key]>400); /* 0x38: no such key */
    /* Key 0 is the top of the rightmost column, 45 of the leftmost. */
    assert(mp_bottom_name_entry_touch(&n,298,83)==0&&mp_bottom_name_entry_touch(&n,298,175)==4);
    assert(mp_bottom_name_entry_touch(&n,19,83)==45&&mp_bottom_name_entry_touch(&n,19,175)==49);
    assert(mp_bottom_name_entry_touch(&n,290,200)==MP_NAME_KEY_OK&&mp_bottom_name_entry_touch(&n,130,200)==MP_NAME_KEY_ERASE);
    /* The variant picker: only its own choices, anything else closes it. */
    for(unsigned count=2;count<=MP_NAME_VARIANTS;count+=2){
        unsigned picks[MP_NAME_VARIANTS]={0},closes=0;n.variants=count;n.variant=1;
        for(unsigned i=0;i<count;++i)n.variant_glyph[i]=60+i;
        mp_bottom_name_entry(image.pixels,&n,font,60,0,0,0);
        for(unsigned y=0;y<214;++y)for(unsigned x=0;x<320;++x){
            int request=mp_bottom_name_entry_touch(&n,x,y);
            if(request==MP_NAME_REQUEST_CLOSE){++closes;continue;}
            assert(request>=MP_NAME_REQUEST_VARIANT&&request<MP_NAME_REQUEST_VARIANT+(int)count);++picks[request-MP_NAME_REQUEST_VARIANT];}
        assert(closes);for(unsigned i=0;i<count;++i)assert(picks[i]>1000);
    }
    write_image("name-entry-variants");
}
/* Quick taps come out in order; NONE is not queued, a full queue drops. */
static void name_entry_queue(void){
    MPNameEntryQueue q={0};assert(mp_name_queue_take(&q)==MP_NAME_REQUEST_NONE);
    for(int start=0;start<2*MP_NAME_QUEUE;++start){
        mp_name_queue_push(&q,MP_NAME_REQUEST_NONE);assert(!q.count);
        for(int i=0;i<MP_NAME_QUEUE+3;++i)mp_name_queue_push(&q,start+i);
        for(int i=0;i<MP_NAME_QUEUE;++i)assert(mp_name_queue_take(&q)==start+i);
        assert(mp_name_queue_take(&q)==MP_NAME_REQUEST_NONE);
        mp_name_queue_push(&q,start);assert(mp_name_queue_take(&q)==start); /* moves the start along */
    }
    mp_name_queue_push(&q,7);mp_name_queue_push(&q,MP_NAME_KEY_OK);mp_name_queue_clear(&q);
    assert(mp_name_queue_take(&q)==MP_NAME_REQUEST_NONE);
}
/* The Slippi connect-code keyboard: each key types itself, over exactly its
 * own rectangle; the code card takes the suggestion; the footer is left alone. */
static void slippi_code(void){
    extern SlippiUiView bottom_stub_slippi;extern int bottom_stub_typed,bottom_stub_suggestions;
    extern const short slippi_ui_key_rects[SLIPPI_KEYS][4];
    unsigned seen[SLIPPI_KEYS]={0};MPBottomState s={0};s.scene=s.mode=8;
    SlippiUiView* v=&bottom_stub_slippi;v->page=SLIPPI_PAGE_CODE;v->key=10;strcpy(v->typed,"TEST");strcpy(v->suggestion,"TEST#001");
    assert(strlen(slippi_ui_keys)==SLIPPI_KEYS);save("slippi-code",&s,0,0);
    for(unsigned y=0;y<240;++y)for(unsigned x=0;x<320;++x){
        bottom_stub_typed=-1;bottom_stub_suggestions=0;
        assert(mp_bottom_online_touch(x,y)==(y<214));
        assert(bottom_stub_suggestions==(x>=8&&x<312&&y>=35&&y<71));
        if(bottom_stub_typed<0)continue;
        const short* r=slippi_ui_key_rects[bottom_stub_typed];++seen[bottom_stub_typed];
        assert((int)x>=r[0]&&(int)x<r[0]+r[2]&&(int)y>=r[1]&&(int)y<r[1]+r[3]);}
    for(int i=0;i<SLIPPI_KEYS;++i){const short* r=slippi_ui_key_rects[i];int rows=r[1]+r[3]>214?214-r[1]:r[3];assert(seen[i]==(unsigned)(r[2]*rows));}
    memset(v,0,sizeof(*v));
}
/* The online stage select: only the frozen Stadium row does anything,
 * whatever page and phase the session is in; the CSS's buttons work again
 * once the CSS is drawn. */
static void slippi_stage(void){
    extern SlippiUiView bottom_stub_slippi;extern int bottom_stub_typed,bottom_stub_suggestions,bottom_stub_alts,bottom_stub_others;
    static const int pages[]={SLIPPI_PAGE_NONE,SLIPPI_PAGE_CSS,SLIPPI_PAGE_CODE,SLIPPI_PAGE_CHAT,SLIPPI_PAGE_SETTINGS};
    MPBottomState s={0};s.mode=8;SlippiUiView* v=&bottom_stub_slippi;v->ready=v->chat_enabled=1;v->ckind=18;
    for(unsigned page=0;page<sizeof(pages)/sizeof(*pages);++page)for(int phase=SLIPPI_PHASE_IDLE;phase<=SLIPPI_PHASE_ERROR;++phase){
        v->page=SLIPPI_PAGE_CSS;v->phase=phase;s.scene=8;mp_bottom_draw(image.pixels,&s,60,0,0,0,0);
        s.scene=9;v->page=pages[page];
        if(page||phase)mp_bottom_draw(image.pixels,&s,60,0,0,0,0);else save("slippi-stage",&s,0,0);
        assert(mp_bottom_online_active(&s));
        for(unsigned y=0;y<240;++y)for(unsigned x=0;x<320;++x){
            bottom_stub_typed=-1;bottom_stub_suggestions=bottom_stub_alts=bottom_stub_others=0;
            assert(mp_bottom_online_touch(x,y)==(y<214));
            assert(bottom_stub_typed<0&&!bottom_stub_suggestions&&!bottom_stub_others);
            assert(bottom_stub_alts==(x>=8&&x<312&&y>=118&&y<158));}
    }
    s.scene=8;v->page=SLIPPI_PAGE_CSS;v->phase=SLIPPI_PHASE_CONNECTED;mp_bottom_draw(image.pixels,&s,60,0,0,0,0);
    bottom_stub_others=0;assert(mp_bottom_online_touch(258,198)&&bottom_stub_others==1); /* DISCONNECT */
    v->home_note=1;save("slippi-home-css",&s,0,0);s.scene=2;save("slippi-home-match",&s,0,0);
    memset(v,0,sizeof(*v));
}
/* Phase 6: the group pages with names in kana and accented letters, stock icon badges in every state, the emblem, the
 * busy reasons, the waiting room's stocks, and Zelda / Sheik following the host's live status. */
#define KANA10 "\xE3\x82\x86\xE3\x81\x86\xE3\x81\x8D\xE3\x82\x86\xE3\x81\x86\xE3\x81\x8D\xE3\x82\x86\xE3\x81\x86\xE3\x81\x8D\xE3\x82\x86"
static lobby_slot door(int kind,int fighter,int color,int chosen){lobby_slot d;memset(&d,0,sizeof d);d.kind=(uint8_t)kind;d.fighter=(uint8_t)fighter;d.color=(uint8_t)color;d.chosen=(uint8_t)chosen;d.level=3;return d;}
extern uint16_t mp_group_badge_drawn[4];
extern char mp_group_strip_text[4][24];
static void group_pages(void){
    MPBottomState s={0};s.scene=1;
    /* the Available Games list: four games covering every badge state */
    GroupView* v=&bottom_stub_view;memset(v,0,sizeof *v);v->page=GROUP_PAGE_LIST;v->count=4;
    const char* hosts[4]={"\xE3\x82\x86\xE3\x81\x86\xE3\x81\x8D","Zo\xC3\xAB",KANA10,"Anna"};
    for(int i=0;i<4;++i){snprintf(v->row[i].host,sizeof v->row[i].host,"%s",hosts[i]);v->row[i].players=i+1;v->row[i].max=4;v->row[i].key=i;}
    lobby_state* l=&v->row[0].lobby;l->slot[0]=door(0,2,0,1);l->slot[1]=door(2,0,0,0);l->slot[2]=door(2,0,0,0);l->slot[3]=door(2,0,0,0);
    l=&v->row[1].lobby;l->slot[0]=door(0,9,1,1);l->slot[1]=door(1,25,2,1);l->slot[2]=door(0,0,0,0);l->slot[3]=door(2,0,0,0);   /* Human, CPU, choosing, closed */
    l=&v->row[2].lobby;for(int p=0;p<4;++p)l->slot[p]=door(0,p*6,p,1);l->phase=LOBBY_MATCH;                               /* in a match */
    l->status.valid=1;l->status.port[0].fighter=19;l->status.port[0].costume=0;l->slot[0]=door(0,18,0,1);                 /* Zelda, now Sheik */
    for(int p=1;p<4;++p){l->status.port[p].fighter=(uint8_t)(p*6);l->status.port[p].costume=(uint8_t)p;}
    l=&v->row[3].lobby;l->slot[0]=door(0,4,5,1);l->slot[1]=door(0,17,5,1);l->slot[2]=door(0,30,0,1);l->slot[3]=door(1,12,4,1);   /* sixth costumes, a bad fighter */
    v->count=3;save("group-list-3",&s,0,0);assert(mp_group_badge_drawn[0]==20);   /* the IN MATCH row's Zelda shows Sheik (19 + 1) */
    v->count=4;save("group-list",&s,0,0);
    /* the strip: a full lobby with a CPU, a closed door and an empty port; names in kana; busy reasons */
    v->page=GROUP_PAGE_NONE;
    GroupStrip* g=&bottom_stub_strip;memset(g,0,sizeof *g);bottom_stub_strip_on=1;g->active=1;g->me=1;g->phase=LOBBY_CSS;g->rules.stocks=4;
    const char* names_[4]={"Anna",KANA10,"Zo\xC3\xAB \xC3\x85ngstr",""};
    for(int i=0;i<3;++i){g->port[i].present=1;g->port[i].signal=3-i;snprintf(g->port[i].name,sizeof g->port[i].name,"%s",names_[i]);}
    g->port[0].door=door(0,8,0,1);g->port[1].door=door(0,0,0,0);g->port[1].busy_why=LOBBY_BUSY_TAGS;g->port[2].door=door(2,0,0,0);
    g->port[3].door=door(1,13,1,1);
    s.scene=8;save("group-strip",&s,0,0);
    assert(!strcmp(mp_group_strip_text[1],"CHOOSING A NAME TAG")&&!strcmp(mp_group_strip_text[2],"CLOSED")&&!strcmp(mp_group_strip_text[3],"CPU"));
    g->port[1].busy_why=LOBBY_BUSY_NAMING;save("group-strip-naming",&s,0,0);assert(!strcmp(mp_group_strip_text[1],"ENTERING A NAME"));
    g->port[1].busy_why=LOBBY_BUSY_RULES;save("group-strip-rules",&s,0,0);assert(!strcmp(mp_group_strip_text[1],"SETTING THE RULES"));
    g->port[1].busy_why=LOBBY_BUSY_SLIDER;g->port[1].door=door(0,0,0,1);save("group-strip-slider",&s,0,0);assert(!strcmp(mp_group_strip_text[1],"CHOSEN"));
    /* the waiting room: 4, 1, 0 and 7 stocks; a time match; Zelda with the live fighter 19 (Sheik) and 18 (Zelda) */
    g->watching=1;g->phase=LOBBY_MATCH;g->status.valid=1;g->status.timer=1;g->status.seconds=125;
    unsigned st[4]={4,1,0,7};
    for(int i=0;i<4;++i){g->port[i].door=door(i==3?1:0,i?i*5:18,0,1);g->status.port[i].kind=(uint8_t)(i==3);g->status.port[i].stocks=(uint8_t)st[i];
        g->status.port[i].damage=(uint16_t)(i*47);g->status.port[i].fighter=(uint8_t)(i?i*5:19);}
    g->port[2].present=1;
    save("group-watch-sheik",&s,0,0);assert(mp_group_badge_drawn[0]==20);
    g->status.port[0].fighter=18;save("group-watch-zelda",&s,0,0);assert(mp_group_badge_drawn[0]==19);
    g->rules.time_mode=1;save("group-watch-time",&s,0,0);
    /* the HOME notice (Phase 5) over the strip */
    g->watching=0;g->phase=LOBBY_CSS;bottom_stub_home_note=1;save("group-home-note",&s,0,0);bottom_stub_home_note=0;
    bottom_stub_strip_on=0;
}
int main(void){
    unsigned char font[287*512];FILE* f=fopen("build/bottom-font.bin","rb");assert(f);assert(fread(font,1,sizeof(font),f)==sizeof(font));fclose(f);
    assert(mp_bottom_art_init(font,"assets/GALE01/files/MnSlChr.usd","assets/GALE01/files/IfAll.usd"));
    for(int i=0;i<8;++i)image.before[i]=image.after[i]=0xdeadbeef;
    assert(mp_bottom_hit(0,214)==0&&mp_bottom_hit(0,215)==MP_BOTTOM_FPS);
    assert(mp_bottom_hit(79,239)==MP_BOTTOM_FPS&&mp_bottom_hit(80,215)==MP_BOTTOM_RATE);
    assert(mp_bottom_hit(159,239)==MP_BOTTOM_RATE&&mp_bottom_hit(160,215)==MP_BOTTOM_VIEW);
    assert(mp_bottom_hit(239,239)==MP_BOTTOM_VIEW&&mp_bottom_hit(240,215)==MP_BOTTOM_GUIDE);
    assert(mp_bottom_hit(320,215)==0&&mp_bottom_hit(0,240)==0);
    MPBottomState s={0};s.stock_mode=1;s.rule_stocks=4;s.rule_minutes=8;s.timer=1;s.seconds=423;
    for(unsigned i=0;i<4;++i){s.players[i]=(MPBottomPlayer){i?1:0,i*7,0,i,4,17+i*52};}
    s.scene=2;save("four-player",&s,1,0);
    s.players[2].kind=s.players[3].kind=3;s.players[0].character=2;s.players[1].character=18;
    save("two-player",&s,0,0);
    s.players[0].stocks=0;save("eliminated",&s,1,0);
    s.scene=8;s.players[0].stocks=4;save("css",&s,0,0);
    s.scene=0;save("title",&s,0,0);
    s.scene=1;save("menu",&s,0,0);
    for(unsigned m=0;m<34;++m){char name[40];s.menu=m;snprintf(name,sizeof(name),"menu-%02u",m);save(name,&s,0,0);}
    s.scene=9;save("stage",&s,0,0);
    save("controls",&s,0,1);
    s.scene=4;s.stock_mode=0;save("training",&s,1,0);
    s.scene=2;s.stamina=1;save("stamina",&s,0,0);
    s.stamina=0;s.players[0].character=19;save("sheik",&s,0,0);
    name_entry(font);name_entry_queue();slippi_code();slippi_stage();group_pages();
    mp_bottom_art_exit();puts("Bottom layout bounds and touch targets passed");return 0;
}
