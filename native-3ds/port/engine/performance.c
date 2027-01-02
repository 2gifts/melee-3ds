#include <melee/gm/gm_1A45.h>
#include <melee/gm/gmresult.h>
#include <melee/gm/types.h>
#include <melee/gm/gm_1A3F.h>
extern int mp_pause_models_full(int slot,int second);
extern unsigned mp_bottom_scene; /* the scene's GameSceneKind */
/* Visual work only: the original simulation, collision, stage platform
 * movement, RNG and fighter animation continue unchanged. Individually
 * switchable in development for same-match profiling. */
volatile unsigned mp_performance_low_poly=1;
volatile unsigned mp_performance_hide_stars=1;
volatile unsigned mp_performance_skip_reflection=1;
/* All stages: omit the extra fighter render and per-surface projected
 * shadow setup. Lighting and the visible fighters still render normally. */
volatile unsigned mp_performance_no_shadows=1;
/* The Start pause, and Camera Mode's while it takes a picture. */
int mp_performance_match_paused(void){return gm_GetDbPauseFlag(1)||gm_GetDbPauseFlag(3);}
/* The Start pause of a match in low poly, where the full models come in one
 * player at a time (pause_models.c). Camera Mode shows them at once. */
int mp_performance_pause_models(void){
    return mp_performance_low_poly&&mp_bottom_scene!=GS_INTRO_EASY&&mp_bottom_scene!=GS_RESULTS&&
           gm_GetDbPauseFlag(1)&&!gm_GetDbPauseFlag(3)&&gm_GetCurrentGameMode()!=GM_CAMERA_MODE;
}
/* Fighters use their low-poly models only while a match runs. In the
 * Start pause nothing moves, so the full models cost no gameplay frames:
 * they come in one player at a time. At once while Camera Mode takes and
 * saves a picture, so the picture shows them. The Training menu keeps low poly: the simulation goes on
 * behind it. On the results screen the winners (a whole team in team
 * battles) pose in full models while the others clap in low poly. The VS
 * splash (Classic mode and online) shows full models up close. */
int mp_performance_fighter_low_poly(int slot,int second){
    if(!mp_performance_low_poly)return 0;
    if(mp_bottom_scene==GS_INTRO_EASY)return 0;
    if(mp_bottom_scene==GS_RESULTS){
        const MatchEnd*m=fn_80174274();
        if(m&&slot>=0&&slot<GM_MAX_PLAYERS){
            const struct MatchPlayerData*p=&m->player_standings[slot];
            int lost=p->is_big_loser;
            if(m->is_teams)lost=p->team<GM_MAX_TEAMS?m->team_standings[p->team].is_big_loser:1;
            if(!lost)return 0;
        }
        return 1;
    }
    if(mp_performance_pause_models())return !mp_pause_models_full(slot,second);
    return !mp_performance_match_paused();
}
