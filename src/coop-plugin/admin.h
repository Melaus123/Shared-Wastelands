// admin.h - THE ADMIN LOGIN AND THE ADMIN COMMANDS, THIS GAME'S END. The pure rules are src/common/adminauth.h (the login, its
// proof, the 103 wire, this game's admin standing on the 101 wire), src/common/admincmd.h (the typed commands, the 97 / 100 wire)
// and src/common/adminwords.h (the lines this game says, and its standing as the world server last gave it). The world server
// (src/coop-store/store_main.cpp OnAdminLogin, OnAdminReq) decides who is an admin now; this file asks it and says what it
// answered, in the chat of this player only.
#pragma once

#include <string>
#include <vector>

namespace coop {

// The chat's typing line was sent with a line starting with '/' (chat.cpp SendFromBox): taken here, never sent as chat. /login,
// /logout, /help and the admin commands; any other slash line is answered with words. A /login line's password is kept only until
// its proof is made (or its challenge is late) and wiped; *typed is wiped here when it is a /login line. MAIN THREAD.
void AdminTyped(std::string* typed);

// ADMIN_LOGIN (103: CHALLENGE, RESULT), ADMIN_STANDING (101) and ADMIN_REPLY (100) from the world server (store.cpp's drain).
// MAIN THREAD.
void AdminArrive(unsigned type, const std::vector<char>& payload);

// Every in-world and title frame (coop.cpp): a typed password whose challenge never came is wiped; a link that ended ends this
// game's admin standing (the world server ends a login with its connection). MAIN THREAD.
void AdminTick();

// THE TOOLBOX'S JOBS THAT CHANGE A CHARACTER (/medic, /heal, /additem): done here, at the K2 safe point (combat.cpp
// detour_tsRagdollUpdates, the AI worker paused), on this game's own characters only; each job's ADMIN_DONE goes up from here.
// MAIN THREAD.
void AdminSafePointDrain();

// Whether a live character is this game's own player character now: in its character index, owned here, of this player's faction - the
// test every typed command uses. MAIN THREAD.
bool AdminOwnsCharacter(void* character);

// THIS GAME IS AN ADMIN NOW (decision 1294 a): the world server's last ADMIN_STANDING on this link says owner (its connection
// proved the owner password, at its door or by /login) or a logged-in admin. A new link is not an admin until its first standing. Only such a
// game sets the world's rules (settings.cpp RulesAuthority). MAIN THREAD.
bool AdminNow();
bool AdminLinked();   /* a request made now would be sent: the link is up and this game is welcomed on it */
// T-1399 fold: true once the world server's standing for this game has arrived on this link (AdminNow is its word only then). MAIN THREAD.
bool AdminStandingKnown();

// THIS PLAYER LOGGED OUT THIS VISIT (owner 1412 b): a /logout was typed in the world this game is in now. Until this game leaves that
// world (store.cpp StoreWorldLoadBegan moves the world-load generation) its remembered login is neither tried by itself (AdminTick)
// nor shown at the world's door on a reconnect (store.cpp StoreAuthAnswer); the password is kept and a typed /login works. MAIN THREAD.
bool AdminLogoutHolds();

// One admin command up, for a button (the PLAYERS tab's MAKE / REMOVE ADMIN, the MULTIPLAYER window's admin password):
// verb = admincmd::Verb, flags = admincmd::kFlagSlot when target is a slot number. The answer comes as this player's chat line.
// `extra` (the new password for kVerbSetPassword) is wiped here once sent. 1 = sent, 0 = not linked, -1 = the request would not
// encode (a text too long). MAIN THREAD.
int AdminRequest(unsigned verb, const std::string& target, unsigned flags, std::string* extra);
/* the same with a map position (/tp's typed x, z) */
int AdminRequestAt(unsigned verb, const std::string& target, unsigned flags, std::string* extra, float x, float z);

// THIS GAME IS THE OWNER'S OWN GAME NOW: the world server's last ADMIN_STANDING on this link says owner. Only then are the MULTIPLAYER
// window's ADMIN PASSWORD part and the PLAYERS tab's MAKE / REMOVE ADMIN shown. MAIN THREAD.
bool AdminOwnerNow();

// The MULTIPLAYER window's DONE with the ADMIN PASSWORD box's text (and the TEST-ONLY lever's sample, the same road): *pw is wiped
// here in every case and never logged. adminwords::kPwKeep (empty: nothing sent), kPwBad (nothing sent), kPwSend (sent; not linked:
// said in the chat). No minimum length (owner 1368). MAIN THREAD.
int AdminSetPassword(std::string* pw, const char* from);

// The PLAYERS tab's MAKE ADMIN (make) / REMOVE ADMIN for the player in `slot`, sent at once; the world server's answer is said in the
// chat (not linked: said here). 1 = sent. MAIN THREAD.
int AdminListChange(int slot, bool make, const char* from);

// The PLAYERS tab's KICK / BAN box, confirmed (verb = admincmd::kVerbKick or kVerbBan): the request the typed /kick or /ban sends,
// naming the player by slot; the world server's answer is said in the chat (not linked: said here). 1 = sent. MAIN THREAD.
int AdminKickBan(int verb, int slot);

// T-247: GAME OPTIONS' MODS tab - USE MY MODS FOR THIS WORLD's YES (and the TEST-ONLY lever's same road): ADMIN_REQ verb 21, sent at
// once; the world server writes this game's greeting list as the world's and every game is told (PLAYER_MODS). `shown` = what the player
// was shown of the world's list (StoreModsShown): the world server replaces only that. 1 = sent. MAIN THREAD.
int AdminUseMyMods(const char* from, const std::string& shown);

// A SAVE OF THE RUNNING WORLD, asked by the owner's own game (common/worldsave.h; the world server makes it). MAIN THREAD, both.
// AdminWorldSaveAsk: 1 = sent, 0 = no link to the world server, -1 = this game is not the owner's, -2 = one is asked and not answered yet.
// AdminWorldSaveState: -1 = none asked since this game started, -2 = asked and not answered, -3 = the link ended first, else the answer, a
// worldsave::SaveCode; *folder (may be 0) = the made save's name.
int AdminWorldSaveAsk();
int AdminWorldSaveState(std::string* folder);

// AN ADMIN'S 'Delete building' (the Level Editor window; common/admindelete.h). MAIN THREAD, both.
// AdminDeleteAsk: the building's key and whether a town owns it, sent to the world server; its answer comes as one line on the screen.
// 1 = sent. AdminDeleteAnswer: build.cpp ends job `job` it was handed with an admintool::DoneCode.
int AdminDeleteAsk(const std::string& key, int town, const char* from);
void AdminDeleteAnswer(unsigned job, int code);

// TEST-ONLY `admintest` (command_channel.cpp; the forms are admincmd.h's TestParse): "ok admintest .." or "error admintest ..". MAIN THREAD.
std::string AdminTestCommand(const std::string& args);

}
