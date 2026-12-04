#ifndef _PUL_DISCORD_INVITE_
#define _PUL_DISCORD_INVITE_
#include <kamek.hpp>
#include <MarioKartWii/System/Identifiers.hpp>

/*
Discord "Invite to play" for friend rooms, WiiCompiled only (real Dolphin's Discord device cannot carry
invites). The host offers its friend code while its friend room is still in the lobby; the game that
accepts the invite registers that friend code like the Register Friend page does and joins the room
like the friend roster does. Who may enter is still decided by the server (mutual friends or open host).
*/

namespace Discord {

extern char clientId[];

namespace Invite {

// Every frame from the section update: offers/withdraws the host's invite, picks up accepted ones and
// joins them from the WFC menus.
void Update(SectionId sectionId);

// From BootIntoSection: true if the game was launched to accept an invite, so it should boot online.
bool TakeBootJoin();

}  // namespace Invite
}  // namespace Discord

#endif
