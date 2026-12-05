/*
 * A netplay player handed to the game's own CPU (docs/NETPLAY.md, "The
 * lobby": a player who leaves a match).  40040.c's main loop calls
 * port_netplay_frame at the top of every frame, on the game's thread; the
 * host (port/host/netmatch.c) says which players are the CPU's from this
 * frame on (host_netplay_cpu: every peer the same frame, agreed through
 * the session), and this makes them so the way the game itself does:
 *
 * - D_802AC660.unk4[i], the battle's setting for player i (54E40.c's
 *   func_8023D9FC: 0 none, 1 a person, "MAN", 2 the CPU, "COM"; the battle
 *   setup, ovl_0B_03, cycles it, and makes an absent controller's 2): 2,
 *   so the next rounds make it a CPU player, as one set up so;
 * - in a round (the scene's flags D_802AC5D0: 4 the battle's, and 1 a scene
 *   change pending, while func_8023CA94 has yet to set the round up), a
 *   player who is a person now (the player's entry D_800AEDF0[i].unk24 1)
 *   is made the CPU's as func_8023CA94 makes one at a round's start:
 *   unk24 2 (5E3F0.c then moves it by the AI's pad, D_802ACF08[i], not
 *   the controller's), func_80251804 (6BBE0.c: the AI's record and its
 *   task) and D_802AC660.unkB4[i]'s 8.
 *
 * Each step is taken only while it isn't done (the state says), so a
 * frame played again after a rollback does it again from the state saved
 * before it, and nothing is done twice.  func_80251804 picks a target
 * among the other players still in the round (func_80251708, until one
 * is: it would never end with none), so with none it waits a frame.
 */
#include "common.h"
#include "player.h"
#include "structs.h"
#include "5E3F0.h"
#include "6BBE0.h"
#include "port.h"

extern UnkStruct_8023A834 D_802AC660;
extern UnkStruct_800AEDF0 D_800AEDF0[5];
extern s32 D_802AC5D0;

int host_netplay_cpu(int player);
void host_netplay_cpu_done(int player);

/* another player func_80251708 could pick as player i's target */
static int has_target(int i) {
    int p;
    for (p = 0; p < 4; p++) {
        if (p == i || (D_800AEDF0[p].unk24 != 1 && D_800AEDF0[p].unk24 != 2) || func_80243EF0(p) != 0)
            continue;
        if (D_802AC660.unk0 == 1 && D_802AC660.unk90[p] == D_802AC660.unk90[i])
            continue;
        return 1;
    }
    return 0;
}

void port_netplay_frame(void) {
    int i;
    for (i = 0; i < 4; i++) {
        if (!host_netplay_cpu(i))
            continue;
        if (D_802AC660.unk4[i] == 1)
            D_802AC660.unk4[i] = 2;
        if ((D_802AC5D0 & 4) && !(D_802AC5D0 & 1) && D_800AEDF0[i].unk24 == 1 && has_target(i)) {
            D_800AEDF0[i].unk24 = 2;
            func_80251804(i);
            D_802AC660.unkB4[i] |= 8;
            host_netplay_cpu_done(i);
        }
    }
}
