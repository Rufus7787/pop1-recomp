/* cheat.c: the Cheats page of the recomp menu (asked for on GitHub, issue #5).
 *
 * Nothing here changes the game's code. The cheats either write the game's
 * own variables once per frame (pop_cheat_frame, from pop_frame), or wrap
 * a few of its routines (m68k_register in front of the lifted function, as
 * traps.c does for PlaySound). With cheat mode off every wrapper calls the
 * original straight away and the game is exactly the original.
 *
 * The game's variables (globals below A5), found in the lifted code; the
 * names are those of the DOS game's source, whose logic this follows:
 *   A5-0x56F4  current_level        A5-0x45C8  next_level
 *   A5-0x459E  the level the copy-protection level (LEVL 15) comes before; -1 once solved
 *   A5-0x4574  rem_min (60)         A5-0x4580  rem_tick (719 = one minute)
 *   A5-0x45BA  hitp_beg_lev (3)     A5-0x45BE  is_show_time
 *   A5-0x45B6  hitp_curr            A5-0x45B8  hitp_max
 *   A5-0x45B0  hitp_delta           A5-0x45AE  guardhp_delta
 *   A5-0x46BA  Char (the character being processed): +5 curr_row,
 *              +6 action (A5-0x46B4, 99 = hurt), +8 fall_y (A5-0x46B2),
 *              +11 charid (A5-0x46AF: 0 kid, 1 shadow, 4 skeleton),
 *              +12 sword (A5-0x46AE, 2 = drawn)
 * and the routines:
 *   CODE 3 0x06B2 a life potion (hitp_max + 1)   CODE 3 0x0584 draw_kid_hp
 *   CODE 3 0x10CA init_game     CODE 3 0x39C6 hurt_by_sword
 *   CODE 3 0x4702 take_hp       CODE 3 0x54B2 the potion's effect
 *   CODE 4 0x00B0 land          CODE 4 0x01DA spiked
 *   CODE 4 0x1776 chomped       CODE 4 0x30AA is_spike_harmful
 *   CODE 4 0x312E fell_on_your_head
 *   CODE 3 0x074A do_delta_hp (every frame of play: also how cheat.c knows
 *                 a level is being played, for the menu)
 * Left alone on purpose: fell_out (falling out of the level's bottom) and
 * the level 12 rule that killing your shadow kills you (CODE 3 0x5832). */
#include "macrecomp/m68k.h"
#include "pop1.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PopCheats g_cheat;

/* 0: unlimited. At most 99: the game writes the minutes left with two digits. */
static const int TIME_MIN[] = { 60, 75, 90, 0 };
static const int HEALTH_MAX[] = { 0, 5, 7, 10 };        /* 0: as the game has it */

static uint32_t a5(void){ return m68k_r32(0x904); }    /* CurrentA5 */
static int  g16(uint32_t off){ return (int16_t)m68k_r16(a5() - off); }
static void s16(uint32_t off, int v){ m68k_w16(a5() - off, (uint16_t)v); }
static int  g8(uint32_t off){ return (int8_t)m68k_r8(a5() - off); }
static void s8(uint32_t off, int v){ m68k_w8(a5() - off, (uint8_t)v); }

#define LEVEL      0x56F4
#define NEXT_LEVEL 0x45C8
#define PROTECT_AT 0x459E
#define REM_MIN    0x4574
#define REM_TICK   0x4580
#define HP_BEG     0x45BA
#define SHOW_TIME  0x45BE
#define HP_CUR     0x45B6
#define HP_MAX     0x45B8
#define HP_DELTA   0x45B0
#define CHAR_FALLY 0x46B2
#define CHAR_ID    0x46AF
#define CHAR_SWORD 0x46AE
#define CHAR_ACTION 0x46B4

static int on(void){ return g_cheat.on; }
static int g_refill;                    /* Refill Health asked for: done in the next play frame */
static int g_play_seen, g_in_level;
static int g_own_max;                   /* the bottles the game itself would give (0: cheats added none) */     /* do_delta_hp ran since the last frame / in the frame before */
static int kid(void){ return g8(CHAR_ID) == 0; }
static int full_god(void){ return on() && g_cheat.god == 2 && kid(); }
static int g_shield;                    /* take_hp does no harm (fell_on_your_head) */

/* the game's routines, lifted */
void fn_3_074a(uint32_t); void fn_3_06b2(uint32_t); void fn_3_10ca(uint32_t); void fn_3_39c6(uint32_t); void fn_3_4702(uint32_t);
void fn_3_54b2(uint32_t); void fn_4_00b0(uint32_t); void fn_4_01da(uint32_t);
void fn_4_1776(uint32_t); void fn_4_30aa(uint32_t); void fn_4_312e(uint32_t);

/* new game: 90 or 120 minutes instead of 60, and the extra health */
static void w_init_game(uint32_t e){
    fn_3_10ca(e);
    if(g16(REM_MIN) == 60 && g16(REM_TICK) == 719) g_own_max = 0;     /* a new game */
    if(!on()) return;
    int t = TIME_MIN[g_cheat.time];
    if(t && t != 60 && g16(REM_MIN) == 60 && g16(REM_TICK) == 719) s16(REM_MIN, t);
    int h = HEALTH_MAX[g_cheat.health];
    if(h && g16(HP_BEG) < h){ if(!g_own_max) g_own_max = g16(HP_BEG); s16(HP_BEG, h); }
}
/* do_delta_hp, once in every frame of play. The game zeroes hitp_delta at
 * the top of its frame and draws the bottles after this, so more bottles
 * and a refill go in here, where the game itself would put them. */
static void w_delta_hp(uint32_t e){
    g_play_seen = 1;
    int h = on() ? HEALTH_MAX[g_cheat.health] : 0, max = g16(HP_MAX), redraw = 0;
    if(h && max > 0 && max < h){            /* more bottles: the new ones come full */
        if(!g_own_max) g_own_max = max;
        s16(HP_MAX, h);
        s16(HP_DELTA, g16(HP_DELTA) + h - max);
        if(g16(HP_BEG) < h) s16(HP_BEG, h);
    }
    else if(g_own_max){                     /* cheats off or fewer: back to the game's own */
        int want = h > g_own_max ? h : g_own_max;
        if(max > want){
            s16(HP_MAX, want);
            int after = g16(HP_CUR) + g16(HP_DELTA);
            if(after > want) s16(HP_DELTA, want - g16(HP_CUR));
            redraw = 1;
        }
        if(g16(HP_BEG) > want) s16(HP_BEG, want);
        if(!h) g_own_max = 0;
    }
    if(g_refill){ g_refill = 0; int d = g16(HP_MAX) - g16(HP_CUR); if(d > 0) s16(HP_DELTA, d); }
    fn_3_074a(e);
    if(redraw){                             /* draw_kid_hp(curr, max): the bar, the extra bottles gone */
        SP -= 2; m68k_w16(SP, (uint16_t)g16(HP_MAX));
        SP -= 2; m68k_w16(SP, (uint16_t)g16(HP_CUR));
        m68k_call(pop_seg_base(3) + 0x0584);
        SP += 4;
    }
}
/* a life potion (one more bottle): counted for the game's own number too */
static void w_add_bottle(uint32_t e){
    if(g_own_max && g_own_max < 10) g_own_max++;
    fn_3_06b2(e);
}
/* A guard's sword. With god mode: sword drawn, the kid still reels from the
 * blow (the game's own "hit" move) but loses nothing; caught without it,
 * where the game would run him through, the blow is simply forgotten
 * (action 99, "hurt", back to 1, as the game itself does when both are hit). */
static void w_hurt_by_sword(uint32_t e){
    if(on() && g_cheat.god && kid()){
        if(g8(CHAR_SWORD) == 2){ g_shield = 1; fn_3_39c6(e); g_shield = 0; }
        else s8(CHAR_ACTION, 1);
        return;
    }
    fn_3_39c6(e);
}
/* take_hp(count) -> 1 if that kills. Weak guards: any hit kills a guard
 * (not the shadow, whom you must not kill, nor the skeleton, who has none). */
static void w_take_hp(uint32_t e){
    if(g_shield && kid()){ M.d[0] = 0; return; }
    int id = g8(CHAR_ID);
    if(on() && g_cheat.weak && id != 0 && id != 1 && id != 4) m68k_w16(SP + 4, 100);
    fn_3_4702(e);
}
/* a potion: full god mode takes the poison's sting away */
static void w_potion(uint32_t e){
    fn_3_54b2(e);
    if(on() && g_cheat.god == 2 && g16(HP_DELTA) < 0) s16(HP_DELTA, 0);
}
/* landing: any fall lands softly (No Fall Damage, or full god mode) */
static void w_land(uint32_t e){
    if(on() && (g_cheat.nofall || g_cheat.god == 2) && kid() && g8(CHAR_FALLY) >= 22) s8(CHAR_FALLY, 0);
    fn_4_00b0(e);
}
static void w_spiked(uint32_t e){ if(full_god()) return; fn_4_01da(e); }
static void w_chomped(uint32_t e){ if(full_god()) return; fn_4_1776(e); }
static void w_spike_harmful(uint32_t e){ fn_4_30aa(e); if(full_god()) M.d[0] = 0; }
static void w_fell_on_head(uint32_t e){
    g_shield = full_god();
    fn_4_312e(e);
    g_shield = 0;
}

void pop_cheat_init(void){
    m68k_register(pop_seg_base(3) + 0x074A, 0, w_delta_hp);
    m68k_register(pop_seg_base(3) + 0x06B2, 0, w_add_bottle);
    m68k_register(pop_seg_base(3) + 0x10CA, 0, w_init_game);
    m68k_register(pop_seg_base(3) + 0x39C6, 0, w_hurt_by_sword);
    m68k_register(pop_seg_base(3) + 0x4702, 0, w_take_hp);
    m68k_register(pop_seg_base(3) + 0x54B2, 0, w_potion);
    m68k_register(pop_seg_base(4) + 0x00B0, 0, w_land);
    m68k_register(pop_seg_base(4) + 0x01DA, 0, w_spiked);
    m68k_register(pop_seg_base(4) + 0x1776, 0, w_chomped);
    m68k_register(pop_seg_base(4) + 0x30AA, 0, w_spike_harmful);
    m68k_register(pop_seg_base(4) + 0x312E, 0, w_fell_on_head);
}

/* Is a level being played (not the title, the story or the end)? */
static int playing(void){ int l = g16(LEVEL); return l >= 1 && l <= 15; }

/* POPCHEATSET="health=3@12,refill@15,goto=5@20,on=1@2": change cheats at a
 * time, for headless checks (the menu can't be scripted). */
static void test_script(void){
    static char buf[512]; static int loaded, done[32];
    const char *e = getenv("POPCHEATSET");
    if(!e) return;
    if(!loaded){ loaded = 1; snprintf(buf, sizeof buf, "%s", e); }
    char tmp[512]; snprintf(tmp, sizeof tmp, "%s", buf);
    int i = 0;
    for(char *t = strtok(tmp, ","); t && i < 32; t = strtok(NULL, ","), i++){
        char k[16] = ""; int v = 0; double at = 0;
        if(done[i]) continue;
        if(sscanf(t, "%15[a-z]=%d@%lf", k, &v, &at) != 3 && sscanf(t, "%15[a-z]@%lf", k, &at) != 2) continue;
        if(pop_wall_ticks() < at * 60) continue;
        done[i] = 1;
        const char *m = "";
        if(!strcmp(k, "on")) g_cheat.on = v;
        else if(!strcmp(k, "health")) g_cheat.health = v;
        else if(!strcmp(k, "god")) g_cheat.god = v;
        else if(!strcmp(k, "refill")) m = pop_cheat_refill();
        else if(!strcmp(k, "goto")) m = pop_cheat_goto(v);
        fprintf(stderr, "[cheat] test %s=%d: %s\n", k, v, m ? m : "");
    }
}

/* once per frame, at the top of the game's loop */
void pop_cheat_frame(void){
    static int logt;
    const char *lg = getenv("POPCHEATLOG");
    if(lg && *lg == '4'){ uint32_t A = a5(); fprintf(stderr, "[cheat4] t %.2f", pop_wall_ticks() / 60.0);
        for(uint32_t o = 0x46BA; o >= 0x4684; o -= 18) fprintf(stderr, "  %04X: f%d x%d y%d d%d r%d", o, m68k_r8(A-o), m68k_r8(A-o+1), m68k_r8(A-o+2), (int8_t)m68k_r8(A-o+3), m68k_r8(A-o+9));
        fprintf(stderr, "\n"); }
    if(lg && *lg == '2') fprintf(stderr, "[cheat2] t %.2f room %d row %d frame %d action %d fall %d alive %d hp %d delta %d\n",
                                 pop_wall_ticks() / 60.0, g8(0x46B1), g8(0x46B5), (uint8_t)g8(0x46BA), g8(0x46B4),
                                 g8(CHAR_FALLY), g8(0x46AD), g16(HP_CUR), g16(HP_DELTA));
    if(lg && ++logt % 30 == 0)
        fprintf(stderr, "[cheat] level %d next %d  time %d:%03d  hp %d/%d (beg %d)  guard hp %d  char %d fall %d\n",
                g16(LEVEL), g16(NEXT_LEVEL), g16(REM_MIN), g16(REM_TICK),
                g16(HP_CUR), g16(HP_MAX), g16(HP_BEG), g16(0x45B4), g8(CHAR_ID), g8(CHAR_FALLY));
    g_in_level = g_play_seen && playing(); g_play_seen = 0;
    test_script();
    if(!on() || !g_in_level) return;
    if(!TIME_MIN[g_cheat.time] && g16(REM_MIN) > 0) s16(REM_TICK, 719);      /* the clock stands still */
}

/* the menu's actions; each returns a message for the toast, or NULL */
const char *pop_cheat_time_changed(int old){
    if(!g_in_level) return NULL;
    int o = TIME_MIN[old], n = TIME_MIN[g_cheat.time];
    if(o && n){ int m = g16(REM_MIN) + n - o; s16(REM_MIN, m < 1 ? 1 : m > 99 ? 99 : m); }
    else if(o && !n) return NULL;                       /* the clock just stops */
    else if(!o && n && g16(REM_MIN) > n) s16(REM_MIN, n);
    return NULL;
}
const char *pop_cheat_add_time(void){
    if(!g_in_level) return "IN A LEVEL ONLY";
    int m = g16(REM_MIN);
    if(m >= 99) return "THAT'S THE MOST (99 MINUTES)";
    s16(REM_MIN, m + 15 > 99 ? 99 : m + 15);
    s16(SHOW_TIME, 1);                                  /* the game says how long is left */
    return "15 MINUTES ADDED";
}
const char *pop_cheat_refill(void){
    if(!g_in_level) return "IN A LEVEL ONLY";
    if(g16(HP_MAX) <= g16(HP_CUR)) return "HEALTH IS FULL";
    g_refill = 1;
    return "HEALTH REFILLED";
}
const char *pop_cheat_goto(int level){
    if(!g_in_level) return "IN A LEVEL ONLY";
    if(level < 1) level = 1;
    if(level > 14) level = 14;
    s16(NEXT_LEVEL, level);
    s16(PROTECT_AT, -1);          /* past the copy protection, as when it has been solved */
    static char m[32]; snprintf(m, sizeof m, "LEVEL %d", level);
    return m;
}
const char *pop_cheat_skip(void){
    if(!g_in_level) return "IN A LEVEL ONLY";
    int l = g16(LEVEL);
    if(l >= 14) return "THIS IS THE LAST LEVEL";
    return pop_cheat_goto(l + 1);
}
int pop_cheat_level(void){ return g_in_level ? g16(LEVEL) : 0; }
int pop_in_level(void){ return g_in_level; }

/* the corner text while cheats are on: "CHEATS" and, if asked, the clock */
const char *pop_cheat_hud(void){
    static char b[40];
    if(!on() || !g_in_level) return NULL;
    if(g_cheat.timer){
        int m = g16(REM_MIN), t = g16(REM_TICK);
        if(!TIME_MIN[g_cheat.time]) snprintf(b, sizeof b, "CHEATS   NO TIME LIMIT");
        else if(m <= 0) snprintf(b, sizeof b, "CHEATS   0:00");
        else snprintf(b, sizeof b, "CHEATS   %d:%02d", m - 1, t * 60 / 720);
        return b;
    }
    return "CHEATS";
}
