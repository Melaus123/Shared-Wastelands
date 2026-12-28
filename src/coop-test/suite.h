/* src/coop-test/suite.h - WHAT THE OFFLINE SUITE'S FILES SHARE (owner decision 1204).
 *
 * The suite was one file, test_main.cpp. Its older, settled tests now sit in suite_part1.cpp .. suite_part7.cpp so that
 * cl /MP8 compiles the files side by side (build.bat). The run order is still kTests in test_main.cpp, and new tests
 * still go in test_main.cpp. Every file opens namespace suite; this header carries the includes, the types
 * more than one file uses, a declaration of every helper one file defines and another calls, and a declaration
 * of every test a suite_part file defines (the table in test_main.cpp names them).
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#ifndef SW_SUITE_H
#define SW_SUITE_H

#include <io.h>   /* T-802 fold: _findfirst over the real squad files */
#include "clockmath.h"
#include "loadlatch.h"
#include "deferredmerge.h"
#include "storemeta.h"
#include "sigscan.h"     /* owner 97a: the byte-pattern scanner that finds the title screen with no address table */
#include "loadermarker.h"   /* mig6 (owner 118): the marker file SharedWastelandsLoader.dll finds the mod by */
#include "modsenabled.h"   /* owner 123/124: is a mod switched on in Kenshi's mod list */
#include "ogreplugin.h"    /* the loader's hand-built Ogre plugin object: its name string's layout */
#include "addrtable.h"   /* P8h: the address table format and the executable fingerprint */
#include "addrhooked.h"  /* rk1: a call-only row another mod has hooked - accepted or refused */
#include "sigtable.h"    /* T-63 stage 7: every address row by its byte pattern when no table matches */
#include "reportroad.h"  /* T-1457: REPORT A BUG on a game the address gate switched off - its rows, verdict, steps, reader */
#include "perfmeter.h"   /* owner 2041: the frame-cost meter (t2041_perf_window) - included at file scope, outside namespace suite */
#include "modlist.h"   /* settings5 S5: the mod list, its diff and its words */
#include "playermods.h"   /* T-938 / T-247: PLAYER_MODS */
#include "admincmd.h"   /* T-247: USE MY MODS is admin verb 21 */
#include "rulesfile.h"   /* T-247: DIFFERENT MODS in rules.txt */
#include "storelink.h"   /* B10-b (review-b10 M-3 / M-7): the store link's two pure decisions */
#include "queuejournal.h"   /* B12 (decision 52): the outage queue's conflict rule and its journal line */
#include "writerladder.h"
#include "cfgtext.h"   /* P8i: shared_wastelands.cfg's text layer - the SAME translation unit the plugin and the MULTIPLAYER panel compile */
#include "steamprobe.h"   /* T-290 S0: the relay probe's words, settle rule, log line and version reader */
#include "relaysplit.h"   /* the Steam link's split and rejoin - the same header the plugin compiles */
#include "steamlisten.h"  /* the Steam listener's cap, arrival verdict, link table, relay-only rule and pump rule - the plugin's header */
#include "relaybridge.h"  /* T-290 S2: the steam:<id> route and the host's bridge decisions - the plugin's header */
#include "steamfriends.h"  /* T-290 S4a: Steam friends find and join a host - the plugin's header */
#include "authproof.h"   /* the world's password: SHA-256, HMAC, PBKDF2, the proof and auth.txt */
#include "accessrule.h"   /* access.txt and the admission decision */
#include "authlock.h"   /* the wrong-password wait */
#include "upnpplan.h"     /* T-53: the router port opening's decisions - when to ask, the entry's text, what is there, when it goes */
#include "routerwire.h"   /* T-597: the mod's own router ask - SSDP, the device description, SOAP, PCP / NAT-PMP */
#include "nametag.h"      /* the name tag over another player's characters - its two lines and its colour */
#include "playerstab.h"   /* T-545: the PLAYERS tab - its rows, words, tab numbers and the other game's lines */
#include "joblever.h"     /* P17 / P43: the jobtest, cagetest and `boxdigest ... players` argument shapes */
#include "panelfit.h"  /* P8i-b: the panel's size refusal and its give-up rule, as pure arithmetic */
#include "../common/hbmath.h"   /* E47-S2: the world-group heartbeat's cadence arithmetic - the same header the plugin compiles */
#include "../common/squadevent.h"   /* T-1084: a world squad's events mark its record due on the heartbeat's early road - the same header the plugin compiles */
#include "panelstatus.h" /* U2: every sentence the MULTIPLAYER panel's status area can say */
#include "doorsync.h"  /* P8n: the door road's last-actor rule, terminal-state test and churn give-up */
#include "doorrec.h"   /* a world door as one world-server record: its id, bytes and rules */
#include "retirewithdraw.h"   /* P8m (H-ghost): the pending-withdraw set as pure transitions */
#include "uidtable.h"         /* mirror1 (crash T487): the uid table's decisions */
#include "uidslots.h"         /* the per-copy word tables' slot bookkeeping (medical.cpp: hunger, knocked out, dead) */
#include "uidlayout.h"        /* M4 (owner 203): a uid is (the making game's slot << 22) | counter */
#include "uidblock.h"         /* M4 fold: the notebook's uid counter blocks */
#include "liverelay.h"        /* M6 (T-197 piece 6): the AREA route, the delivery sets and CATCHUP */
#include "liveowner.h"        /* M7a A1 build 1 [a1b1-t0]: generations, receipts, ROSTER, the road to one game */
#include "preload.h"         /* T-346 slice 1: the records before the load (world-server protocol 67, RECORD_FEED kinds 5-8) */
#include "recordfeed.h"       /* T-313: the record feed (world-server protocol 63, RECORD_FEED 58) */
#include "aoifilter.h"        /* T-1339: the forward filter (world-server protocol 153) */
#include "pumpcarry.h"         /* the world-server link's carry and its MOVE collapse */
#include "liveenvelope.h"     /* M5a (T-197 piece 4): the LIVE envelope, its routes and the relayed sender id */
#include "ownerroute.h"       /* M7b slice 1 (T-197): a request to its target's owner, an answer back to its asker */
#include "peergone.h"         /* M8 (T-197 piece 8): PLAYER_GONE and the per-player removal rule */
#include "../common/p113reuse.h"   /* PROBE P113 (reuse): same object or a new one at the address */
#include "../common/livechar.h"    /* may the mod call into a stored Character pointer */
#include "../common/watchpick.h"   /* which player character a game watches and when it lets him go */
#include "../common/loadedzones.h"   /* the loaded set from the engine's active-zone list */
#include "../common/recordpos.h"   /* T-694: which known position a record this game writes takes */
#include "../common/modversion.h"   /* the mod's version */
#include "../common/lostcopy.h"   /* MSG_RESEND's bytes, the owner's verdict, the lost-copy book, the stale-row rule */
#include "../common/stalecopy.h"  /* a repeat SPAWN over a stale copy; a copy whose owner is in an area not loaded here */
#include "../common/chatwire.h"   /* in-game text chat - the message bytes, the words, Tab, search, the kept lines, chat.cfg */
#include "../common/dupsquad.h"   /* the duplicate report over one squad record's engine bytes */
#include "joinstage.h"        /* M11a S1 (T-197 piece #10): the join stage, the join gate, PLAYERS and JOIN_STAGE */
#include "presence.h"         /* M11 C1 (T-197, to-do M11): is another player in this world; the area tie-break with no host */
#include "../common/poselayer.h"   /* T-307: the layer table's held state as a pose - the pick and the settle rule */
#include "../common/aimstamp.h"   /* T-330: the owner's aim stamp, its word and the copy's raise / lower step */
#include "arrivals.h"         /* M11 C2 (T-197, row M11): which other player has just entered the world */
#include <ctime>
#include "areaclaim.h"   /* B13: what the notebook remembers across a restart - the area-claim rule, the slot rule and the three file lines */
#include "diskformat.h"   /* owner 429: the folder format number */
#include "datadir.h"    /* PP3: the player's data folder */
#include "worlddir.h"   /* W1w (decisions 58, 59): world names, world folders, display names, the migration plan */
#include "areadrop.h"   /* W1-b (T240; review 2026-09-22 H2/H3): the effective area map - an absent reporter keeps its areas */
#include "spawnage.h"   /* P1 (animal age): the MSG_SPAWN payload - SendSpawn and OnSpawn call these, the suite round-trips them */
#include "gpoptions.h"   /* settings2 S2: the gp.* / gt.* keys and ranges */
#include "recruitmult.h"   /* recruit3: the recruitmult host option */
#include "weatherwire.h"   /* P7s (F553): the MSG_WEATHER payload keyed by the region stringID - the plugin and the notebook call these */
#include "saywire.h"      /* P3 (read-parity3 GAP 3): the MSG_SAY payload - SendSay and OnSay call these */
#include "crimewire.h"    /* crime3: a character's current crime, sent by its owner */
#include "prisonwire.h"
#include "treatwire.h"   /* heal1 */
#include "cageask.h"     /* a guard's caging asked of the owner until it is answered */
#include "cagemove.h"    /* a caged copy moved to the cage its own game names */
#include "namewire.h"    /* names1 */
#include "insidewire.h"  /* P25 fold 2: MSG_INSIDE */
#include "profiles.h"    /* prof1 */
#include "uidrive.h"     /* pp1: the TEST-ONLY UI driver verbs' name table */
#include "restoreguard.h"   /* restore1a */
#include "slavewire.h"   /* slave1 */
#include "capturewire.h"   /* P11 */
#include "shotwire.h"   /* P104 fix: MSG_SHOT */
#include "meleewire.h"   /* MSG_MELEE_DECIDED and which game decides a melee blow */
#include "swinggate.h"   /* the swing credit of a copy of another player's character */
#include "shotgate.h"   /* T-330: the shot credit, which game decides a bolt's hit, MSG_SHOT_FIRED */
#include "handwire.h"   /* T-330: MSG_HAND and the copy's draw / put-away decision */
#include "fightlog.h"   /* the [FIGHT] lines: name cleaning, the event ring and its cap */
#include "hitwire.h"   /* fight parity: the decided blow on HIT and the attack move on SWING */
#include "blockpick.h"   /* T-1101 step 5: MSG_BLOCK_PICK and the defender's owner's arrived picks */
#include "effectwire.h"   /* T-327: MSG_EFFECT */
#include "orphanhold.h"   /* T-306 (owner decision 226; fold 1): when an orphaned zone tick sends its player sector as unknown */
#include "gamelink.h"   /* link1 (T416): the game link's ENet timeouts and the joiner's re-dial */
#include "talkwire.h"    /* P26 stages 1-3: the MSG_TALK payload */
#include "talktown.h"    /* whose outposts and room a talk's conditions are about */
#include "talkcursor.h"  /* T-737: the talk cursor's decisions */
#include "hirewire.h"    /* recruit1 */
#include "paritywire.h"  /* par1 */
#include "snapdigest.h"  /* snap1 (user decision 2026-09-26) */
#include "researchwire.h"  /* loot2b: RESEARCH_BOX and research_boxes.txt lines */
#include "townrebuild.h"   /* towns2: the game's marker rule, the 5-day timer, the version wait, the sight test and the group verdict */
#include "townpending.h"   /* T-580: which notebook notes hold a town's creation back (decision 34) */
#include "townreoffer.h"   /* T-392 (owner 335 a / 337 a): the town gates' set-aside causes and the re-offer decision */
#include "layouthold.h"   /* T-966: whether the residents re-run holds the interior's plan load */
#include "barwire.h"  /* refill1: TOWN_BAR, town_bars.txt lines and the refill decisions */
#include "owedpop.h"   /* T-581: the owed town populations - the row, its wire, its file line and both sides' decisions */
#include "townrefill.h"
#include "worldkeep.h"   /* T-612: the slots.txt shrink check, the world export manifest and the alias table */
#include "worldreset.h"  /* --reset-world: which entry of a world folder is kept, moved or set aside */
#include "storegate.h"   /* the world server's entry rules: who may talk, field bounds, the per-connection allowance, the recycle folder */   /* each town's recorded losses, RECORD_GONE's town, the record tally and the one-refill decision */
#include "emptytown.h"   /* T-636: the unexplained-empty-town verdict, the once-per-town rule and the line */
#include "worldrelwire.h"  /* par24: WORLD_REL and world_relations.txt lines */
#include "lootroute.h"    /* loot2c part B: the materialise / give routes' pure decisions */
#include "boxowner.h"     /* inv4: who writes a player building's storage (the owner rung) */
#include "takeone.h"     /* par1 (parity P1): the AI take-one road */
#include "invnet.h"      /* inv2a: the inventory safety net's pure diff and baseline follow */
#include "looptick.h"   /* M15 (T-197): the world server's once-a-second jobs on a fixed schedule, message handling budgeted per pass */
#include "sendbound.h"    /* M16 (T-197): what waits to be sent - direct until full, latest-value keeps the newest, the rest never dropped */
#include "enetresend.h"   /* the wait before a lost guaranteed packet is sent again (our copy of ENet) */
#include "sendbundle.h"   /* M13: one packet per pass per destination - lanes, the size budget, the bundle wire */
#include "writequeue.h"   /* M14 (T-197): the world server's write queue - order per file, one writer, failures lose nothing after them */
#include "buildwire.h"   /* build1-b */
#include "placeinput.h"  /* a placement input height = live y less the ground height */
#include "recname.h"     /* a record's data file name: the world server's folder and a game's mirror */
#include "mirrorkeep.h"  /* T-985 C1: the kept mirror folder and the kept record table */
#include "areafile.h"    /* T-985: this game's area file - where its people are, kept beside the record table */
#include "farmwire.h"    /* par16 */
#include "powerwire.h"   /* P47 */
#include "bountywire.h"   /* crime5: a character's bounties between its owner and its copies */
#include "garmentdetail.h" /* quality1: per-item details after the CLOTHING list */
#include "bldqueue.h"   /* the building events waiting for the main thread */
#include "bagwire.h" /* inv3a: a handed-over backpack's contents on ITEM_REQUEST / ITEM_CONFIRM */
#include "kitcell.h" /* kit2 (owner 102): each kit item's cell on MSG_CLOTHING, and the copy's placement rule */
#include "itemstatwire.h" /* items9: ITEM_MOVE op 4 CHARGES, op 0's [BAG1][OWN1] tail, snapshot detail stats, itemtest set */
#include "statswire.h"    /* S1 (read-stats): the 44-value stats block - SPAWN's tail and MSG_STATS */
#include "statewire.h"     /* K1 (read-carry): the MSG_STATE payload - SendState and OnState call these */
#include "limbwire.h"      /* LIMBS: the limb block of MSG_STATE and the copy's plan per limb */
#include "squadtest.h"     /* statstest: the lever's argument shape and the stat levels */
#include "houserow.h"      /* T-1495: the house a player's piece belongs to */
#include "bedmatch.h"      /* BED1 (T263/T264): which interior piece a bed key names - PoseBedViaLayout calls this */
#include "bedhandoff.h"    /* the owner enters a bed from the carry, as the engine does */
#include "ownedmirror.h"  /* O1 (recheck-c2b): the owned-uid mirror IsUidMineAnyThread reads from worker threads */
#include "ragdollrest.h"  /* R3 (read-ragdoll): the pending rest moves the 0x7D38D0 detour takes */
#include "installtext.h"  /* installer1 (stage 6): Setup's Plugins_x64.cfg edit, the Steam library list, the Workshop rule */
#include "runboost.h"   /* T-189 runboost (H051): running / boost / decide / ceiling */
#include <cmath>        /* T-189: std::sqrt, std::fabs */
#include "getupcrawl.h"   /* T-178 crawl1 (H050): owner up / copy ready / MOVE drives a crawler */
#include "copyjudge.h"   /* T-573: the copy judge held while the simulation is stopped; a given-up copy re-armed */
#include "goalrefill.h"  /* T-918: the take gives the character its default goal set back */
#include "sneakwire.h"    /* the owner's stealth mode in STATE bit 7, and what the copy's game does with it */
#include "slotwire.h"      /* stand1: the per-slot stand-in names and the N-party zone owner swap */
#include "copykeep.h"     /* copy1: a copy keeps its blood across the stats push; a refused kit item goes to its own section */
#include "pathlead.h"     /* D3 (read-pathend): the path drive's lead / near-end / too-close / landed arithmetic */
#include "followplay.h"   /* the follow drive: the stamped recording, the replayed target, never past N, the stop rules */
#include "floorplace.h"   /* T-424: a copy on another floor than its stopped owner is placed at the owner's height */
#include "stateptr.h"     /* T-296 fix 2 (H055): a platoon's state record (+0x40) lives outside its own container */
#include "groundkey.h"    /* inv5 phase 0 (P090): the ground key - compose, parse, near miss, bag match */
#include "ctxkey.h"       /* the context map's squad-id key: the id and the faction the squad was built under */
#include "givelate.h"     /* give1: the late-give removal, the cancel refunds, the confirmdelay parse */
#include "itemescrow.h"   /* inv7c: the escrow state machine */
#include "groundshow.h"   /* p105g-test: P105g - the shown ground pickup */
#include "groundname.h"   /* ground items' shared names */
#include "groundrec.h"    /* T-697: an area's ground items as one world-server record, and the server's rule */
#include "groundsync.h"   /* T-697 step 2: what a game does with an area's ground record */
#include "boxrec.h"       /* T-823: one box's contents as one world-server record, and the server's rule */
#include "piecerec.h"     /* one built piece as one world-server record, and the server's rule */
#include "zonerec.h"      /* T-609 part 2: a zone record's stamp (H1) and the world server's holder rule (W) */
#include "walkdrop.h"     /* T-609 part 2 (H4): a dismantled building leaves the memoised building list */
#include "holdwire.h"     /* P105 build 2: HOLD / LAND - the trailers, the absorb rule, where a LAND goes, the answers */
#include "ownpick.h"      /* P105: an own pickup out of a container this game writes - its removal published at once */
#include "wanderspawn.h"  /* T-1235: the [SPAWN] wander line - distances to every player's characters, the cap */
#include "rcgive.h"       /* T-1079: a give made without the cursor - the drain's pairing by record and units */
#include "undoarm.h"      /* T-1266: the cross-game undo's arm from live facts, and the fixed ending of a take neither sent nor undone */
#include "showmove.h"     /* T-164 non-shop road: the show-at-once decisions */
#include "ownerwire.h"    /* inv6: the stolen mark as an identity - the OWN1 block, the journal b2 fields, the D5-2 choice */
#include "gearwire.h"     /* an item's uniform and crafter - the GEM1 block, the GEML tail, the journal b3 fields */
#include "itemtail.h"     /* which optional block comes next in an ITEM_REQUEST / ITEM_CONFIRM tail */
#include "standinpurge.h" /* inv7a: the stand-in purge at load - one character's steps */
#include "copysquadid.h"  /* a copy squad never saves under an id another squad holds */
#include "savesquadforeign.h"   /* T-710: whose characters a save squad file holds; the fence for this game's own record */
#include "ownrec.h"       /* mmo1: the own-squad record writer's names, index line, write decisions and pacing */
#include "handrec.h"      /* T-889 step 2: the hand-over record pp.handover, its decisions and MSG_ITEM_HANDOVER */
#include "hovground.h"    /* T-1039: which ground item a hand-over line may remove */
#include "permdelete.h"   /* the permanent delete's path-inside check and which saves go */
#include "copybody.h"     /* crash2: the animal copy body-rebuild skip rule */
#include "kolook.h"       /* a copy met while its owner says knocked out is dressed before its knockdown */
#include "humantest.h"    /* T-293: the human class rule */
#include "orphanpurge.h"  /* orphan1: the leaf gate's unlinked arm and the orphan cleanup's steps */
#include "dirlevels.h"    /* tickwait: EnsureDir's folder levels */
#include "arearec.h" /* T-1084 step 3: the area-recorded marks (R5), the unrecorded-wake refusal (R6), the authority's build arm */
#include "squadwriter.h" /* T-1 B1: one writer per NPC squad - follow-leader, the receiver's squad-position take, copy-squad keep-awake */
#include "squadwriterreg.h" /* T-1084 step 5: the world server's per-squad writer register */
#include "townverwire.h" /* TOWN_VER: one town version per placed town, the revision rule, the key, owner decision 260 */
#include "campwire.h" /* T-929: CAMP - the world's camp list */
#include "campgame.h" /* T-929 part 1: the game's side of the camp list */
#include "squadlead.h"   /* T-1 B1 restructure: MSG_SQUAD_LEAD wire and the book of the other game's announcements */
#include "removalreason.h"   /* M7a3: the engine's removal reason - an unload is never sent as a death */
/* T-1 B3 restructure (protocol 89): keeperwire.h retired - the squad's money is tested through squadlead.h */
#include "tradecharge.h"   /* T-164 B4-1: the real charge of a player trade; the keeper lever's affordable pick */
#include "shopstock.h"
#include "keeperaim.h"   /* lev343-tests (owner 343 b): where `buytest keeper` aims */
#include "townprices.h"   /* the town price record (T-1590 piece 3) and the holder's price-leg test */
#include "shopwire.h"   /* T-164 B4-4 intercept: the gate, amount/price, reservation/escrow, holder verdicts, the shop blocks */   /* T-164 B4-4: shop recognition by the trader's home pieces, the piece by item record, the keeper's pot */
#include "shopcancel.h"   /* the holder's steps on a home shop trade's cancel and settle-only request, over a copy of the record */
#include "wanderrestock.h"   /* T-1 B2 (owner 109): who restocks a wandering trader */
#include "reqserial.h"   /* T-336: the request counter's random base per launch */
#include "celldrift.h"   /* T-172 tinc: the copy's cell-drift repair and the leftover test */
#include "logbudget.h"   /* T-879: the release build's quiet-logging gate and the drift test */
#include "linkkeep.h"   /* T-1118 (a): the save window that keeps the world-server link serviced - nesting, kinds, totals, log cap */
#include "linekeep.h"   /* T-910: the bug report's keeper-lines.txt - the first and the newest lines of one kind */
#include "logrotate.h"   /* T-417: the names of the mod log's kept copies of earlier launches */
#include "pausemenu.h"   /* T-514: where the pause menu's rows go */
#include "modsask.h"     /* T-1634: mods-ask.cfg - the worlds whose mods question is not asked again */
#include "tagcfg.h"      /* T-1153: tags.cfg - the three name-tag parts the MULTIPLAYER window keeps */
#include "addrlookup.h"  /* T-524: the internet address from the lookup websites */
#include "bugreport.h"   /* T-461: REPORT A BUG - words, scrub, compressor, budget, zip, the nearby-log messages */
#include "portraitdefer.h"   /* T-804: the dialogue window's portrait refresh, held off the AI thread */
#include "dlgwinguard.h"     /* T-831: the dialogue window never calls through a removed character */
#include "tradewinguard.h"   /* T-1230: the trade window never calls through a freed trader */
#include "twinsleep.h"       /* T-761: a save-born non-player twin no game drives here - put to sleep or taken */
#include "editorstate.h"     /* the editorstate verb's argument and the editor's per-recruit body test */
#include "teamwire.h"   /* T-546 step 3: the player-faction membership table and TEAM (60) */
#include "teameffect.h"   /* T-546 step 4: what membership does - the pin, the tag's colour and line 2, base access, a notice's names */
#include "teamstanding.h"   /* T-546 step 5: the shared standing */
#include "teamresearch.h"   /* T-546 step 6: the shared research */
#include "teamscreens.h"   /* T-546 step 7: the faction screens - the bottom line, the boxes, the message lines */
#include "teamorders.h"   /* T-546 step 7: the orders a teammate's character is not offered */
#include "teamally.h"   /* T-546 (owner 512): a teammate's faction answers ally / not-enemy as one's own */
#include "uniqslot.h"     /* first sight of an alive named character, the elsewhere set, the dead set, the record-member filter */
#include "fallenwire.h"   /* T-556: the fallen list - snapshot byte form, list trimming, squad choice, road */
#include "moneywire.h"   /* T-810: money between players - the wire, the pp.money record, the ledgers */
#include "resurrectfee.h"   /* T-556: the resurrection fee and its host options */
#include "optionvalue.h"   /* T-1202 fold: the world server's check of a rule row (store_main.cpp OptionValueOk's body) */
#include "fallentab.h"   /* T-556: the FALLEN tab - its words and states */
#include "relside.h"   /* T-563: the entry a faction-relations changer wrote */
#include "titleart.h"   /* T-513: the mod's title art - the cover crop and the note's place on it */
#include "factionkey.h"   /* an NPC faction travels by its stringID */
#include "templatekey.h"   /* T-922: a character's template travels by its stringID */
#include "u8path.h"   /* UTF-8 <-> UTF-16 for the wide file calls */
#include "corpsedecay.h"   /* T-653: a copy's dead body is held short of the rot limit; its owner decides */
#include "spawnpace.h"   /* T-599: copies made under a frame budget, in arrival order */
#include "fontguard.h"   /* T-730: the font guard - MyGUI's getFontName body, the jumps to it, the empty name */
#include "writefail.h"   /* T-1028 (log only): why a store write failed, in words */
#include "zonediff.h"    /* T-1351 (owner 1664): what differs between a refused save of an area and the newest saved copy - log only */
#include "zonekeep.h"    /* RESET WORLD's kept pieces: the area record container, the players' pieces, the kept list (and poskey.h) */
#include "keptwire.h"    /* KEPT: the kept pieces laid back - the wire, the row state and both sides' decisions */
#include "townkeep.h"    /* TOWNS: the players' outposts carried into a reset world */
#include "baseshow.h"    /* T-811: SHOW - the teammates' outposts on the map */
#include "carrycheck.h"  /* carryread / carryset: RESET WORLD's carry as counts and exact sums */
#include "squadorigin.h"  /* a squad's origin slot: its number's block, or for a save squad the game that runs it now */
#include "numberblock.h"  /* T-642: where a faction's squad counter stands in this game's number block */

#include "captormem.h"   /* who caged a prisoner, as the engine remembers it, on every game */
#include <cstdio>
#include <limits>   /* par24 */
#include <algorithm>   /* par24 */
#include <io.h>        /* _findfirst: t_address_tables_count_matches */
#include <cctype>      /* std::isalnum: t_address_bindings_fit */
#include <cstring>
#include <cstddef>   /* offsetof */
#include <string>
#include <vector>
/* the headers test_main.cpp included further down, among its tests */
#include "aoi.h"   /* T-985 step 2A: the ring math, the classification, the per-game ledger and the area index */
#include "ownpark.h"   /* a stolen mark parked until its owner is on this game */
#include "townwake.h"   /* T-936: a newly founded outpost woken at the next safe point */
#include "buildnear.h"   /* T-923: the engine's "Can't build too close to another town." decision (the canbuild lever) */
#include "buildpick.h"   /* T-906: the building-swap pick's list walk and the world-stable draw */
#include "typetally.h"   /* the per-link message-type tally of the [NET] TRAFFIC REPORT line */
#include "squadbirth.h"   /* T-999: a squad's birth flag - the keep question, the discard delete, the world server's judgement, the retire rule */
#include "shoprec.h"   /* one shop building's restock state as one world-server record, and the restock gate's rules */
#include "setupstock.h"   /* a shop's set-up restock and a keeper's unknown money when the counters hold the world server's stock */
#include "windowbound.h"   /* T-986 (drift bound): the native combat window's distance bound */
#include "lookchange.h"   /* T-1556: an owner's look changed after its first send is sent again */
#include "bodymatch.h"   /* does the body drawn fit the race and sex on record */
#include "townmove.h"   /* T-924 fault 2: a teammate's outpost copy moved to the sent centre */
#include "squadsplit.h"   /* T-948 b: a squad of copies is not split; a copy is not moved to a new squad */
#include "sameidpair.h"   /* T-1097: one live platoon per world squad id - the same-id copy yield, its twin step and the pair guard */
#include "tplnobody.h"   /* T-1090: a building whose resident template makes nobody */
#include "thingaccess.h"   /* T-942: own / teammate / friend / stranger (owner 1187 a, 1188, 1189 a) */
#include "itemnotice.h"    /* T-942 / owner 1191: the item notice's grouping and wording */
#include "npcsense.h"   /* T-943: the NPC senses' and memory's player tests and the teammate list */
#include "deadcarrier.h"   /* T-1604: a pack whose carrier is dead - the owner search's order and the death list's copy-out */

using namespace coopclock;

namespace suite {

/* test_main.cpp: the runner's counters */
extern int g_tests;
extern int g_failed;
extern const char* g_name;
extern int g_thisFailed;
extern int g_skipped;
extern int g_thisSkipped;

/* test_main.cpp */
void Fail(const std::string& what);
void Skip(const std::string& why);
std::string D(double v);
std::string I(int v);

using namespace coopwriter;

/* suite_part1.cpp */
const char* KindName(int k);
const char* VerdictName(int v);

struct TestRow { const char* name; void (*fn)(); };

/* suite_part2.cpp */

/* copy3: a fake section grid for coopkeep::KitFirstFreeCell - taken = any occupied cell under the footprint; records
   the furthest right/bottom edge ever asked, so a probe outside the grid is caught */
struct Copy3Grid { int iw, ih, maxRight, maxBottom, asked; unsigned char cell[8][8]; };
int Copy3Taken(void* ctx, int x, int y);
void Copy3Init(Copy3Grid* g, int iw, int ih);
owedpop::Row T581Row(unsigned kind, const char* key, const char* sid);

/* suite_part3.cpp */
coopprof::SaveDirSeen Pp5Dir(const char* name, const char* world, const std::string& prof, unsigned gen, unsigned long long t);
void GearTabFields(const std::string& s, std::vector<std::string>* f);
void Mmo2PutKeyI(coopown::PodBuf* b, const char* k, int v);
std::vector<std::string> T802V(const char* a, const char* b = 0, const char* c = 0);
void T802Rec(std::vector<char>* v, int type, const std::string& sid, int handS, int charCount, const std::vector<std::string>& refs,
             const std::vector<std::string>& targets, const std::vector<std::vector<std::string> >& states, const char* handPrefix = 0, int handTo = 0,
             const int* money = 0, const float* anchor = 0, const float* anchorSpot = 0, const coopown::RecSettings* set = 0);
std::vector<char> T802Squad(bool withA, bool withB, int charCount, bool shareItem, bool listA, int variant = 0);

/* suite_part4.cpp */
std::string T693Key(float x, float z, float y, coopground::GroundKeyParts* parts);
struct T313Sink
{
    std::map<std::string, std::string>* dst;
    size_t operator()(const std::string& k, const std::string& v) { (*dst)[k] = v; return k.size() + v.size(); }
};
void t_t1643_pend_list();       /* suite_part8.cpp: the pieces waiting to be made, however many (pendlist.h) */
std::string T313ReadFile(const char* path);
void t_t1643_usable_dump();     /* suite_part8.cpp: the TEST-ONLY dump of every loaded usable building */
/* ---- A RECORD A GAME ALREADY HOLDS CROSSES THE WIRE AS ITS HEADER ONLY (src/common/recordfeed.h HELD, FeedHeldCovers): the HELD
   wire, the rule against the game's own apply on every small combination of stamps, and a join whose world changed during the load ---- */
struct T985Row
{
    long long file, pos; unsigned int owner;
    T985Row() : file(0), pos(0), owner(0) {}
    T985Row(long long f, long long p, unsigned int o) : file(f), pos(p), owner(o) {}
    bool operator==(const T985Row& o) const { return file == o.file && pos == o.pos && owner == o.owner; }
};
struct T985Srv
{
    int hasFile; long long file, pos; unsigned int owner; size_t payload;
    T985Srv() : hasFile(0), file(0), pos(0), owner(0), payload(0) {}
    T985Srv(int h, long long f, long long p, unsigned int o, size_t n) : hasFile(h), file(f), pos(p), owner(o), payload(n) {}
};
std::string T985Key(int i);
void T985ApplyFull(std::map<std::string, T985Row>* t, const std::string& k, long long f, unsigned int o);
void T985ApplyPos(std::map<std::string, T985Row>* t, const std::string& k, long long p);
const size_t kT985Header = 120;
/* the world server's page sender: SendRecordTo (the full record, then a later position), or the header only when the game holds it */
struct T985Wire
{
    std::map<std::string, T985Row>* game;
    const std::map<std::string, coopfeed::HeldRow>* held;
    unsigned int full, header; size_t fullBytes, headerBytes;
    T985Wire(std::map<std::string, T985Row>* g, const std::map<std::string, coopfeed::HeldRow>* h) : game(g), held(h), full(0), header(0), fullBytes(0), headerBytes(0) {}
    size_t operator()(const std::string& k, const T985Srv& r)
    {
        if (held != 0)
        {
            const std::map<std::string, coopfeed::HeldRow>::const_iterator h = held->find(k);
            if (h != held->end() && coopfeed::FeedHeldCoversKey(k, h->second.fileStamp, h->second.posAt, h->second.owner, r.hasFile, r.file, r.pos, r.owner) == 1)
            {
                T985ApplyPos(game, k, coopfeed::FeedHeldHeaderStamp(r.hasFile, r.file, r.pos));
                ++header; headerBytes += kT985Header; return kT985Header;
            }
        }
        if (r.hasFile && r.file > 0) { T985ApplyFull(game, k, r.file, r.owner); if (r.pos > r.file) T985ApplyPos(game, k, r.pos); }
        else T985ApplyPos(game, k, r.pos);
        ++full; fullBytes += r.payload + kT985Header; return r.payload + kT985Header;
    }
};
std::map<std::string, coopfeed::HeldRow> T985HeldAtServer(const std::map<std::string, T985Row>& game, const std::map<std::string, T985Srv>& srv);
void T985Snapshot(const std::map<std::string, T985Srv>& srv, T985Wire* w);
void T985TableAsWritten(const std::map<std::string, T985Srv>& srv, std::map<std::string, T985Row>* g);

/* suite_part5.cpp */
cooffect::EffectMsg T327Req();
coopprof::SaveDirSeen T490Dir(const char* name, const char* world, const std::string& prof, const std::string& id, long long savedUnix);
swfallen::Fallen T556Snap(unsigned int uid, const char* name);

/* suite_part6.cpp */
keptwire::Row T36b2Row(unsigned row);
std::string T36b2Pieces(const std::vector<keptwire::Row>& rows);

/* suite_part7.cpp */
coopgrec::GroundRow T697Row(const char* name, const char* sid, unsigned int qty, float x);
bool T697RowSame(const coopgrec::GroundRow& a, const coopgrec::GroundRow& b);

/* test_main.cpp */
cooppar::ParityItem T823BoxItem(const char* sid, int x, int y, int qty);
std::vector<char> T1045Rec(const std::string& key, unsigned int gen, int writer, int owner, unsigned int flags, unsigned int placement, float progress);

/* suite_part7.cpp */
int T1047cSawWrites(int bands);
int T1047cSawFull(int bands, int* fullOk);
int T1047cFlapWrites(unsigned int stepMs, unsigned int ms, unsigned int holdMs);
size_t T1080BodyEnd(const std::string& src, size_t at);
size_t T1080DefAt(const std::string& src, const char* head);
int T1080BodyHas(const std::string& src, const char* head, const char* needle);
townkeep::TownRow T1047fRow(int owner, float x, float z, unsigned id, const char* key);

/* the tests the suite_part files define, in each file's order */

/* suite_part1.cpp */
void t_wl_r1_refuses_when_not_loaded_here();
void t_wl_r2_sole_loaded_writes();
void t_wl_r3_tie_break_by_slot();
void t_wl_peer_unknown_is_never_sole_loaded();
void t_wl_exactly_one_writer_over_consistent_views();
void t_wl_r4_refuses_past_the_grace_from_every_input();
void t_wl_no_notebook_slot_answers_no_answer();
void t_wl_every_rung_is_reachable();
void t_clock_decide_never_writes_below_current();
void t_clock_decide_engine_held_writes_nothing();
void t_clock_decide_join_jump_is_bounded_and_two_way();
void t_clock_decide_forward_bound_refuses();
void t_clock_decide_cap_is_a_fraction_of_the_measured_advance();
void t_relay_resting_speed_is_the_last_real_one_not_zero();
void t_relay_consensus_is_the_minimum_over_games_that_voted();
void t_clock_wire_round_trip_and_truncation();
void t_clock_speed_mod_change_is_a_vote();
void t_clock_shared_hours_interpolates_and_refuses_a_stale_reading();
void t_clock_decide_dead_band_and_join_jump_precedence();
void t_clock_forward_set_never_below_current();
void t_clock_dialogue_pause_suppressed_in_a_session_only();
void t_clock_menu_pause_by_mode_site_session();
void t_clock_menu_pause_world_close_clears_marks();
void t_clock_menu_pause_game_menu_follows_state();
void t_clock_relink_no_jump();
void t_clock_pull_converges();
void t_worldgen_bump_once_per_load();
void t_clock_pull_seed_bound_refuses_in_and_out_of_the_window();
void t_crc32_known_vectors();
void t_storemeta_v5_round_trip();
void t_storemeta_v4_upgrades_to_v5();
void t_store_refuses_a_truncated_payload();
void t_store_refuses_a_crc_mismatch();
void t_store_promotes_the_previous_version();
void t_store_upgrade_defers_an_unreadable_payload();
void t_store_upgrade_promotes_a_prev_pair_over_a_torn_payload();
void t_store_pass2_keeps_the_position_instead_of_dropping_the_record();
void t_store_an_empty_or_damaged_meta_line_is_refused_not_guessed();
void t_store_every_folder_shape_keeps_every_committed_version();
void t_store_an_unreadable_current_payload_is_never_promoted_over();
void t_uniques_merge_after_a_deferred_load_refuses_a_revival();
void t_clock_merge_after_a_deferred_load_never_moves_backward();
void t_p97_leaf_nomap_refuses_every_slot();
void t_p97_announce_nomap_refuses_every_slot();
void t_cfg_write_round_trips_through_the_parser();
void t_cfg_addr_rule();
void t_cfg_panel_field_validators();
void t_cfg_join_addr_port();   /* T-793 */
void t_cfg_sanitise_typed();
void t_cfg_incomplete_reason();
void t_pp3_datadir_choose();
void t_pp3_identity_migration_table();
void t_pp3b_identity_state_table();
void t_pp3c_bad_player_cfg_two_starts();
void t_pp3d_identity_kind_and_box();
void t_pp3e_case2_only_when_nothing_recoverable();
void t_pp3b_session_cfg_strips_identity();
void t_pp3b_old_panel_cfg_and_prefill();
void t_pp3b_store_root_default();
void t_pp3_player_cfg_round_trip();
void t_t1583c_cfg_header_refresh();
void t_pp3_cfg_datadir_key();
void t_cfg_hosttoken_key();
void t_cfg_ownerpw_key();
void t_pp3_test_keys_layered();
void t_cfg_roots_absent_is_unchanged();
void t_cfg_roots_parse_refuse_and_round_trip();
void t_cfg_parser_bounds_and_notes();
void t_panel_fit_is_decided_from_the_window_rectangle_alone();
void t_panel_refusal_advances_the_streak_and_gives_up_at_the_cap();
void t_kit3_owned_mirror_exact_only_while_nothing_is_missing();
void t_o1_owned_mirror_matches_the_set_through_tombstones_and_full();
void t_retire_withdraw_a_retired_uid_is_owed_an_unload();
void t_retire_withdraw_link_down_defers_and_never_consumes();
void t_retire_withdraw_restore_cancels_and_a_same_tick_pair_sends_nothing();
void t_retire_withdraw_an_unannounced_uid_is_resolved_without_a_send();
void t_b10_v5_line_upgrades_to_v6_with_an_unknown_owner();
void t_b10_v2_v3_v4_chain_to_v6_keeps_the_payload_fields();
void t_b10_v6_round_trips_every_owner_value();
void t_b10_a_bad_owner_field_is_refused_not_zeroed();
void t_b10_translate_predicate_and_every_one_of_its_four_exits();
void t_b10_owner_field_from_slot();
void t_b10_rotation_tells_a_locked_source_from_a_locked_destination();
void t_b10_a_failed_rollback_never_also_reads_as_a_clean_one();
void t_b10_the_uniques_retry_republishes_the_whole_merged_map();
void t_b10_c11_the_zone_file_writer_follows_the_ladder();
void t_b10b_an_unknown_owner_round_trips_through_the_index_line();
void t_b10b_the_repush_stays_owed_while_the_link_is_down();
void t_b10b_a_store_protocol_mismatch_is_refused_in_words();
void t_panel_one_guard_owns_both_size_minimums();
void t_panel_numbers_carry_no_locale_separators();
void t_panel_status_picks_one_of_five_states_and_a_host_alone_is_not_connected();
void t_panel_notebook_and_give_up_sentences_name_their_numbers();
void t_d3_path_lead_near_end_extend_and_landed();
void t_follow_playback_target_at_delay();
void t_follow_bounded_guess_and_limit();
void t_follow_keep_walk_from_owner_speed();
void t_follow_never_past_and_pace();
void t_follow_stop_detect_and_order();
void t_follow_npc_copies();
void t_follow_replay_idle();
void t_follow_stop_trailing_report();
void t_follow_behind_schedule();
void t_follow_stop_left_without_moving_report();
void t_follow_goal_resend();
void t_follow_movestop_on_live_road();
void t_join1_notebook_addr_for_joiner();
void t_addr1_notebook_dial_from_welcome();
void t_t632_create_pos_agrees();
void t_t296_state_wake_decide();
void t_addr_pattern_refusal_clears_every_slot();
void t_sig_row_from_a_call();
void t_addr_optional_row_miss();
void t_t1453_review_folds();
void t_t1429_s15_s16_lines();
void t_camp_loose_items();
void t_camp_held_named();
void t_t1429_f1753_inside();   /* T-1429 F1753 design (a): a camp piece's inside byte */
void t_t1457_report_road();
void t_rk1_addr_hooked_call_only_verdict();
void t_rk1_addr_uses_all_call_only();
void t_t1447_addr_hook_chain();
void t_t1725_changed_row_verdict(); void t_t1725_place_and_file(); void t_t1725_wiring(); void t_t1725_caller_rows(); void t_t1725_hook_stays(); void t_t1729_off_by_mod();   /* a row another mod changed, judged by the game's file and the jump's form (addrhooked.h AddrChange) */
void t_t1476_sig_road_declared_use();   /* T-1476 (F2011, owner 1876): the signature road applies each row's declared use */
void t_addr_signatures_resolve_every_kind_and_refuse_anything_less();
void t_addr_fingerprint_is_the_four_numbers_and_a_bad_header_writes_nothing();
void t_addr_table_parser_reads_every_kind_and_names_what_it_refuses();
void t_addr_a_corrupted_table_refuses_and_never_passes_by_default();
void t_door_a_holder_word_plays_the_swing_and_the_rest_snap();
void t_door_a_played_swing_is_ours_until_it_lands();
void t_door_the_lock_word_is_applied_by_the_engine_lock_calls();
void t_door_every_lock_word_is_reachable();
void t_door_a_lock_no_detour_saw_is_a_local_write();
void t_door_a_live_row_lock_no_detour_saw_is_queued();
void t_door_last_actor_is_reported_not_reverted();
void t_door_only_terminal_states_are_compared();
void t_door_give_up_counts_corrections_that_were_undone();
void t_door_drain_drop_and_re_registration_booking();
void t_door_churn_re_arms_after_thirty_seconds_of_agreement();
void t_door_origin_byte_is_parsed_and_an_unknown_one_is_ignored();
void t_door_a_lost_report_retries_and_is_abandoned_at_the_bound();
void t_p113_reuse_decide();
void t_t920_notstored_judge();
void t_livechar_judge();
void t_t1630_reused_row();   /* suite_part1.cpp: a body at the address of a removed person's row - himself or somebody new */
void t_t1630_reused_record();   /* suite_part8.cpp: and his squad's record lets the removed one go */
void t_door_an_abandoned_report_stays_abandoned_until_the_door_agrees();
void t_door_a_holder_word_is_refused_only_for_a_settled_own_door();
void t_door_a_key_with_no_row_resolves_through_the_parent_building();
void t_b12_the_conflict_rule_takes_every_branch();
void t_b12_the_writtenat_rule_would_have_let_the_replay_win();
void t_b12_a_journal_line_round_trips();
void t_b12_a_corrupt_journal_line_is_dropped_not_guessed();
void t591_home_key_rides_the_v7_line();
void t805b_player_house_and_cleared_home();
void t755_copy_home_owed_and_load_override_keep();
void t_b12_a_v6_index_line_upgrades_to_v7_with_seq_zero();
void t_t1334_home_none_rehome_decide_and_load_order();
void t_t1334_fold1_blank_runner_newer_owed_and_cleared_by();
void t_t1508_copy_home_check_decide();
void t_b12b_a_seq_echo_applies_to_a_known_key_and_is_counted_for_an_unknown_one();
void t_b12a_the_door_drain_is_unchanged_by_the_outage_queue();
void t_b12c_a_zero_sequence_carries_no_information();
void t_b12c_an_entry_behind_this_games_own_replay_is_not_a_foreign_conflict();
void t_b12c_the_own_ahead_mark_travels_in_the_journal_line();
void t_b12c_only_state_families_supersede_and_the_cap_is_bounded();
void t_t1671_owed_when_full();     /* a write the journal file has no room for is kept, in its turn */
void t_t1671_owed_newest_wins();   /* the newest state in the owed one's place and file */
void t_t1671_owed_drop_in_place();   /* entries leave, the others are neither copied nor reordered */
void t_t1671_owed_frame_share();     /* the own files: a few per frame, all in the end */
void t_t1671_owed_given_line();      /* the journal names the files that wait to be deleted */
void t_t1671_resend_time();          /* the time line of a resend */
void t_t1671_owed_read_back();     /* a quit or a crash with something owed: the same list again */
void t_t1671_owed_wiring();        /* store.cpp keeps to the tested rules */
void t_t962_store_sock_could_arm_only_while_a_welcome_can_come();
void t_b12e_a_down_link_with_a_server_configured_is_re_dialled();
void t_t592_frozen_area();
void t_b13_the_three_file_lines_round_trip_and_a_corrupt_line_is_dropped();
void t_b13_a_known_id_gets_its_old_slot_even_when_a_new_id_dialled_first();
void t_b13_the_playerid_survives_a_cfg_round_trip_and_a_v41_game_is_refused();
void t_b13c_a_silent_old_connection_on_the_same_id_is_evicted_and_a_live_one_refuses();
void t_link1_the_game_link_outlasts_a_load_and_a_joiner_redials_with_backoff();
void t_m1_the_notebooks_named_limits_are_refused_in_words();
void t_b13b_a_refusal_names_its_reason_and_only_the_protocol_one_mentions_deploying();
void t_w1b_an_absent_reporter_keeps_its_areas();
void t_w1b_a_present_reporter_is_taken_exactly();
void t_p1_spawn_round_trips_the_age_and_an_old_payload_reads_0();
void t_p1_a_bad_age_is_clamped_and_a_truncated_spawn_is_refused();
void t_k1_state_round_trips_with_and_without_carrying();
void t_r3_state_round_trips_with_and_without_rest();
void t_pose_state_round_trips_with_and_without_actpose();
void t_bed1_state_outer_key_round_trips_and_50_payload_reads_empty();
void t_par5_state_hunger_round_trips_absent_and_cut_reads_not_carried();
void t_limbs_state_block_round_trips_and_malformed_reads_absent();
void t_limbs_plan_limb_per_owner_and_copy_state();
void t_limbs_quality_refit_robot_class_and_limbtest_args();
void t_statstest_args_and_levels();
void t_squadtest_args();
void t_par6b_medical_update_death_call_by_return_address();
void t_bed1_pick_piece_key_exact_near_tiebreak_and_refusals();
void t_bed1_pick_refuses_a_lone_piece_a_floor_away();
void t_r3_rest_table_post_take_withdraw();
void t_t1673_fallen_place_decisions();
void t_t1673_fallen_place_wiring();
void t_s1_stats_block_round_trips_and_refuses_truncated_and_nonfinite();
void t_s1_send_rule_and_spawn_stats_tail();
void t_quality1_garment_details_block();
void t_bag23_path_block();
void t_p94_parity_serve_trusted();
void t_t481_parity_ground_tail();
void t_t697_listing_left();
void t_t697_catchup_world_add();
void t_t481_ground_catch_up_plan();
void t_t481_ground_catch_up_rejoin();
void t_p109_parity_pull();
void t_t1268_box_wait();   /* T-1268 */

/* suite_part2.cpp */
void t_bag23_parity_box_packs();
void t_kit2_kit_cells_block();
void t_bag23_kit_bags_block();
void t_inv3a_bag_rows();
void t_inv3a_fold_decisions();
void t_t600_bail_and_slave_ask();
void t_t1557_owner_ask();
void t_arrest2_prison_wire();
void t_p42_restraint_lock();
void t_bed_prison_wire();
void t_heal1_treat_wire();
void t_t1b1_keep_awake();
void t_t1b1_follow_action();
void t_t1b1_xfer_take();
void t_m7a3_removal_reason_class();
void t_m7a3_removal_is_unload();
void t_m7a2_handover_once();
void t_m7a2_context_platoon_record();
void t_t574_block_squad_other_game();
void t_m7a3f3_announced_three_state();
void t_m7a3f3_handed_over_supersede();
void t_m7a3f3_handed_over_wake();
void t_m7a3f3_handed_over_sweep();
void t_m7a3f4_retire_refused_when_mine();
void t_t1b1_reason_and_pos();
void t_t1b1_agreed_leader();
void t_t1b2_wander_restock_decide();
void t_t1b2f_wander_split_deadlines();
void t_t1b3r_squadlead_cats_wire();
void t_t1b3r_squadcats_book_and_copy_write();
void t_t1b3r_handover_adoption_order();
void t_t1b3r_inflight_hold();
void t_t1b3f_m1_no_copy_write_into_own_pot();
void t_t1b3f_m2_undo_decided_at_send();
void t_t1b3f_m2_announced_net_of_inflight();
void t_t1b3f_m2_takeover_held();
void t_t1b3f_m3_final_announce_before_release();
void t_t1b3f_l1_undo_exact_price();
void t_t1b3f_l3_resends_gated();
void t_t1b3f_l4_stale_cats_record_cleared();
void t_t1b1_squadlead_wire();
void t_t1b1_squadlead_book();
void t_t1b1_announced_pair();
void t_t1b1_crossing();
void t_t1b1_engine_leader();
void t_sig97a_scan();
void t_address_tables_count_matches();
void t_recruit3_mult();
void t_settings2_gp_values();
void t_prof1_profiles();
void t_names2a_faction_row();
void t_h068_default_faction_numbers();
void t_h069_freed_names_are_free();
void t_t717_faction_reload();   /* T-717: a faction name on reload, cases A-D (pull request 4 task 2) */
void t_t368_unique_names();
void t_t368_format_owed_reply();
void t_t368_names_all_typed();
void t_names1_name_wire();
void t_recruit1_hire_wire();
void t_melee_decided_wire();
void t_melee_decided_decide();
void t_melee_decided_paced_and_counted();
void t_p104_shot_wire();
void t_t311_shot_reactions();
void t_t1264_wound_stand_in();
void t_slave1_slave_wire();
void t_p11f6_slave_gate();
void t_p11f5_chain_wire();
void t_p11_capture_wire();
void t_stand1_slot_wire();
void t_p106_owner_lookup();
void t_p106_zone_names_every_player();
void t_p106_fold1();
void t_p106_world_players_wire();
void t_p106_owner_two_bytes();
void t_area_writer_standins();
void t_copy1_keep_decisions();
void t_copy3_animal_route();
void t_t959_area_flag();
void t_t1076_ring1_party();
void t_t1261_holder_only();   /* T-1261 (owner decision 1531): only the named holder makes a town's people */
void t_t1261_folds();   /* T-1261 review folds: the wake waits for the naming; set-aside work kept until another game's naming is confirmed */
void t_t1285_area_charge();
void t_t1665_new_game_screen();   /* T-1665: a town goes to a game that is playing, not to one at its new-game character screen */
void t_t1268_holder_only();
void t_t1077_player_sector_wire();
void t_t1077_player_sector_list();
void t_t1077_onareas_rows();
void t_t1077_party_halo_list();
void t_t1077_receipt_and_roster_near();
void t_t1076_mid_load_defer();
void t_t392_defer_cause();
void t_t392_reoffer_decide();
void t_t581_wire();
void t_t581_table();
void t_t581_file();
void t_t581_load_cause();
void t_t581_commit();
void t_t581_two_games();
void t_t589_settle();
void t_t581_after_rerun();
void t_t581_fold();
void t_t438_residents_aside();
void t_towns2_rebuild_decisions();
void t_refill1_bar_decisions();
void t_loot2b_research_wire();
void t_loot2c_takes_wire();
void t_snap1_digest();
void t_par1_parity_wire();
void t_p15_destroyed_state();
void t_t903_help_harvest();
void t_build1b_place_wire();
void t_build1c_state_wire();
void t_build1h_place_owner_slot();
void t_build1h_house_owner();
void t_build1e_furniture_wire();
void t_build1f_roster_request_wire();
void t_t988_piececheck();
void t_t274_zonescan();
void t_t720_world_node_mine_state();
void t_help1_fold5();
void t_help1_fold4();
void t_help1_fold3();
void t_help1_wire();
void t_help1_fold();
void t_help1_decisions();
void t_p87_reconcile();
void t_p87f3_owner_rule();
void t_p87rf1_copy_marks();
void t_p87_copy_list_ceiling();
void t_p87root_copy_list();
void t_p14_tombstone_kill();
void t_p14f1_ledger();
void t_p14f2_ledger();
void t_p14f3_ledger();
void t_p14f4_folds();
void t_p14f5_holder();
void t_p87f1_tombstones();
void t_par13_owed_remove();
void t_house2_task_gate();
void t_house2_late_place();
void t_house2_place_nonce_wire();
void t_build1d_remove_wire();
void t_crime5_bounty_wire_and_additions();
void t_par20_bounty_clear_reaches_the_owner();
void t_t356_sight_cells_one_per_other_player();
void t_t356_sight_stub_golden_bytes();
void t_t968_foliage_cells_stay_put();
void t_crime3_wire_round_trips_and_send_decision();
void t_crime_kinds_wire();
void t_crime_copy_write_decisions();
void t_crime_fold2_copy_held();
void t_crime_fold1_trespass_load_death();
void t_crime_relev_dedupe();
void t_p3_say_round_trips_and_refuses_hostile_lengths();
void t_p3b_send_event_gate_blocks_a_copys_own_chats();
void t_p26s0_talk_target_kind_splits_mine_partner_npc();
void t_p26s0_talktest_parse();
void t_p25_name_levers_parse();
void t_p26s6_talksight_parse();
void t_p26s1_talkwire_round_trip_caps_and_refusals();
void t_p26s5_talkwire_act_round_trip_caps_and_side_table();
void t_t430_carried_person_shares_and_hand_over();
void t_p26s1f1_talkwire_every_truncation_is_trunc();
void t_t737_talk_cursor_decisions_wire_and_rate();
void t_t737f1_talk_cursor_ask_click_and_fresh_hover();
void t_p25_talkwire_request_and_new_fields();
void t_p25_intercept_request_order_and_local_windows();
void t_t478_bail_end();   /* T-478 step 3 */
void t_t478_surrender();   /* T-478 step 4 */
void t_t478_sell();   /* T-478 step 5 */
void t_t478_buy();    /* T-478 step 6 */
void t_t1242_books_wire();   /* T-1242 */
void t_t1242_books_plan();
void t_t1242_books_hold();
void t_t1242_books_holder();
void t_t1242_books_owed();
void t_t1242_books_wiring();
void t_t1145_bounty_cond();
void t_t1145_bounty_wiring();
void t_t1726_sent_replies();
void t_t1726_sent_replies_wiring();
void t_t1727_long_lists(); void t_t1727_query(); void t_t1727_talker_standing(); void t_t1727_wiring();   /* suite_part7.cpp: long reply lists; whose standing decides a line */
void t_t1730_town_rules(); void t_t1730_best_level(); void t_t1730_recruit(); void t_t1730_recruit_listing(); void t_t1730_best_not_known(); void t_t1730_town_gone(); void t_t1730_levers(); void t_t1730_wiring();   /* suite_part7.cpp: whose outposts and room a talk's conditions are about */
void t_p25f2_click_event_and_not_started_why();
void t_t719_copy_own_end_action_every_branch();
void t_t1053_copy_line_refused_decision_and_order();
void t_t726_talk_order_log_due_outcome_and_nth();
void t_p25_talktest_nearcopy_parse();
void t_t430_lever_shapes_parse();
void t_p26s1_talkprompt_parse();
void t_p3b_say_classify_splits_pass_through_and_checks_replays();
void t_p3b_say_marks_match_exact_text_once();
void t_p7s_weather_round_trips_by_region_name();
void t_p7s_weather_refuses_hostile_and_old_payloads();
void t_w1w_world_names_refuse_what_windows_refuses();
void t_w1w_display_names_and_the_playername_cfg_key();
void t_w1w_the_world_table_is_sorted_and_skips_what_is_not_a_world();
void t_t1038_editor_reset_population();

/* suite_part3.cpp */
void t_pp5_profile_save_folder();
void t_pp6_one_press_load();
void t_mp3_played_words();
void t_prof3_profiles_screen_words();
void t_mp5_game_options_rows();
void t_t556f_fee_rows();
void t_mp4_hosting_address_pick_and_players();
void t_w1w_the_migration_plan_moves_each_file_once_and_reverses();
void t_w1w_an_interrupted_migration_resumes_from_where_it_stopped();
void t_w2f_world_file_names_are_reserved_and_a_finished_migration_is_not_resumed();
void t_w2a_the_migration_journal_round_trips_and_refuses_what_it_never_writes();
void t_w2a_unmigrate_steps_never_overwrite_and_replay_is_resumable();
void t_w3_the_welcome_round_trips_with_and_without_the_world();
void t_w3_a_game_confirms_adopts_or_refuses_the_notebooks_world();
void t_t318_plugin_rows();
void t_settings5_mod_check();
void t_t246_mods_warn_and_admit();
void t_t247_world_list();
void t_t246_fold_notice();
void t_settings5_fold_operator_only_and_recheck();
void t_loot2d_retract_reasons();
void t_mirror1_index_release_keeps_every_live_entry_findable();
void t_mirror1_adopt_drive_despawn_reclaim_decisions();
void t_t758_new_body_stale_row();
void t_mirror1_fold_row_refusal_sweep();
void t_mirror1_rejoin_fits_after_leave();
void t_t925_sweep_one_road();
void t_t354_fill_to_bound_then_refuse();
void t_t354_release_reuse_at_bound();
void t_t354_not_shown_to_owner();
void t_par1_takeone_route();
void t_t608_npc_buy_gate();
void t_t608_npc_buy_road();
void t_inv2b_direct_writes();
void t_inv2a_net_diff();
void t_inv4_owner_writer();
void t_inv4_one_writer_property();
void t_loot2c_route_decisions();
void t_inv5_ground_key_p1();
void t_t497_ground_tell_except_requester();
void t_t497_ground_recent_keys();
void t_p2p3p4_ground_route();
void t_t931_spill_wait();
void t_inv5_ground_key();
void t_carry_sums();
void t_t832_item_tail();
void t_inv6_owner_wire();
void t_t853_give_lapse_revoke_and_late_yes_square();
void t_t889_give_row_by_player_presence_and_retry_hold();
void t_t1087_give_done_and_close_merge();
void t_give1_late_give_and_cancel_refunds();
void t_inv6p2_owner_tails();
void t_ground_player_mark();
void t_mmo1c_podbytes();
void t_mmo5_host_left();
void t_mmo5_fold();
void t_mmo4_leave_save();
void t_t251p2_created_save();
void t_mmo8a_build_record();
void t_ui5_panel_screens();
void t_n1_press();
void t1403_start_progress();
void t_m11flip_world_door_press_and_redial();
void t_reset_world_panel();
void t_t1592_reset_strip_standings();
void t_t1592_reset_strip_files();
void t_t1592_fold_record_world_and_stage();
void t_t1701_reset_buildings_box_over_own_folder();
void t_t1701_reset_buildings_player_away();
void t_t1701_reset_two_players_and_outpost_ids();
void t_t810_money_fold();
void t_t810_money_fold2();
void t_t810_money_fold3();
void t_t810_money_fold4();
void t_mmo3_records();
void t_mmo3_fold();
void t_mmo2_overlay_roster();
void t_t802_moved_after_save();
void t_t1062_settle_per_person();
void t_t802_fold2_strip_rules();
void t_t802_strip_last_member();
void t_t823_squad_head();
void t_t823_restore_roster();
void t_t802_real_squad_files();
void t_mmo1c_compare_due();
void t_mmo1_ownrec();
void t_tickwait_dir_levels();
void t_t1020_save_folder_every_level();   /* T-1020: a save's folder made, every level; a failure counted once */
void t_orphan1_orphan_purge();
void t_inv7a_standin_purge();
void t_inv7a2_purge_triggers_and_id_carry();
void t_t707_copy_squad_id();
void t_t1474_copied_id_any_faction();
void t_inv7a3_own_id_supersede_and_woken_recheck();
void t_inv7e2_reloaded_copy_retire();
void t_restore1b1_ownhigh_checkpoints();
void t_restore1b1_fold();
void t_restore1b1_fold2();
void t_restore1a_world_guard();
void t_crash2_copy_body_decide();
void t_t500_ko_look_gate();
void t_t293_human_class_by_vtable();
void t_area2_fold_sweep_request();
void t_mmo6_ledger();
void t_t251_overlay_window();
void t_hb_due_on_turn_floor_and_giant_rule();
void t_hb_budget_defers_and_never_drops();
void t_hb_wake_loaded_skip_is_the_first_soon_visit_only();
void t_inv7c_escrow();
void t_hb_queue_sends_in_deadline_order();   /* T-1552 (F2420 C step 2) */
void t_hb_queue_repeat_mark_keeps_first_time();   /* T-1552 (F2420 C step 2) */
void t_hb_queue_big_record_goes_when_the_bucket_allows();   /* T-1552 (F2420 C step 2) */
void t_hb_queue_floor_every_squad_within_its_period();   /* T-1552 (F2420 C step 2) */
void t_hb_queue_overload_and_lateness_counted();   /* T-1552 (F2420 C step 2) */
void t_hb_queue_time_limit_stops_the_step();   /* T-1552 (F2420 C step 2) */
void t_hb_queue_debt_bounded();   /* T-1552 review fold F1 */
void t_hb_queue_trade_goes_ahead_under_debt();   /* T-1552 review fold F2 */
void t_hb_queue_real_size_refusal_in_the_step();   /* T-1552 review fold F7 */
void t_hb_queue_overload_first_mark_and_asleep();   /* T-1552 review folds F3 F4 F5 */
void t_sqev_event_marks_the_record_due();
void t_sqev_burst_of_events_is_one_send_per_window();
void t_sqev_member_set_changes();
void t_sqev_non_writer_event_sends_nothing();
void t_sqev_money_and_home_rules();
void t_sqev_restock_names_the_squad_or_its_active_part();
void t_sqev_wake_window_and_note_verdict();
void t_sqev_position_mark_at_the_sleeping_step();
void t_sqev_early_mark_only_without_a_record();
void t_sqev_limb_band_fingerprint_marks_a_crossing();
void t_sqev_hurt_causes_mark_only_a_squad_this_game_writes();
void t_sqev_move_note_stamp_is_newer_than_the_record();   /* T-1429 review fold 1 */
void t_sqev_hurt_skips_players_and_keeps_dropped_notes();   /* T-1429 review fold 4 */
void t_sqev_window_closes_on_people_and_ends_after_drain();
void t_sqev_ring_reserves_before_it_fills();
void t_sqev_ring_bounds_money_notes();
void t_sqev_off_thread_event_is_queued_not_applied();
void t_inv7c_fold();
void t_inv7c_fold2();
void t_inv7d_owner_arrive();
void t_items9_stat_wire();
void t_par24_world_relations_table();
void t_par24_fold_standins_echo_operator_seed();
void t_t616_node_writer_mine_op();
void t_t1429_ground_diff();
void t_t1533g_review_folds();   /* suite_part3.cpp: review 2026-12-04 of T-1533 D1 */

/* suite_part4.cpp */
void t_t609_build_farm_kinds_apart();
void t_t904_wall_hit();
void t_t1044_power_network();
void t_p47_power();
void t_p47_look_queue();
void t_p47_offmain_verdict();
void t_t1455_power_diag();
void t_p47_completion_switch();
void t_par16_farm();
void t_runboost_owner_runs();
void t_runboost_boost_speed();
void t_runboost_decide();
void t_runboost_ceiling();
void t_runboost_ease();
void t_crawl1_owner_up();
void t_crawl1_copy_ready();
void t_crawl1_move_drives();
void t_crawl1_state_bit();
void t_sneak_state_bit();
void t_sneak_copy_action();
void t_crawl1_goal_name();
void t_installer1_pcfg_add_remove();
void t_installer1_steam_paths();
void t_t1364_copy_needed();
void t_mig6_marker_parse();
void t_mig6_modscfg_lists();
void t_t522_modscfg_after_ok();
void t_t522_ogre_plugin_name_layout();
void t_t522_ogre_object_locator();
void t_m15_fixed_schedule_keeps_its_grid();
void t_m15_pass_budget_ends_at_budget_or_due();
void t_m15_flood_cannot_starve_the_jobs();
void t_m14_fifo_order_and_failure();
void t_m14_keygate_holds_in_arrival_order();
void t_m14_held_position_merge();
void t_m14_held_merge_per_record_id();
void t_lev343_keeper_aim();
void t_t1389_keeper_form();
void t_t1120_keeper_hold();   /* T-1120 */
void t_t1120_stale_hold();   /* T-1120 shoptest stale */
void t_t1120_stale_wiring();   /* T-1120 shoptest stale */
void t_t1120_slot_follows_stub();   /* T-1120 fix 1: the open window's rebuild slot follows the jump stub */
void t_b44_piece_recognition();
void t_b44i_gate();
void t_b5_caravan_holder();
void t_b5f1_caravan_unadopted();
void t_b5f2_caravan_leader();
void t1007_caravan_one_road();
void t_b44i_precheck();
void t_t164p2_drag();
void t_b44i_amount_price();
void t_b44i_dedupe();
void t_b44i_fit();
void t_t1549_land();
void t_t1549_cover();
void t_t1549_fit();
void t_t861_arrive_units();   /* suite_part4.cpp: T-861 - no room on arrival: the money back and the undo */
void t_t861_arrive_wiring();
void t_b44i_late();
void t_b44i_record();
void t_b44i_settle();
void t_t447_partial_sale();
void t_b44i_holder();
void t_b44i_wire();
void t_b44_piece_by_record();
void t_m4_old_prefix_collides_new_layout_does_not();
void t_m4_uidmake_never_collides_across_slots();
void t_m4_mint_refusals_are_counted_and_never_mint_zero();
void t_m4f_restarted_game_never_repeats_a_uid();
void t_m4f_slot_1023_and_the_last_block();
void t_m4f2_blocks_bound_to_their_link();
void t_m4f2_refused_grant_keeps_the_ask_pacing();
void t_m4f2_sweep_counts_once_per_stretch();
void t_m4f_minter_asks_at_three_quarters_and_refuses_stale_grants();
void t_m4f_spawn_for_own_uid_refused();
void t_m4s_seat_pick_lowest_free_with_space();
void t_m4s_freed_seat_continues_above_its_high_water();
void t_b44_keeper_pot_choice();
void t_t1b4r_charge_sign_and_exact_undo();
void t_t1b4r_charge_ticket_window();
void t_t1b4r_charge_is_trade();
void t_t1b4r_charge_claim_own_buyer();
void t_t1b42_refund_pick();
void t_t215_keeper_follows_refund();
void t_t215_keeper_class_at_move();
void t_t215_refund_runner_keeper_undone();
void t_t215_refund_local_only_keeper_undone();
void t_t215_refund_copy_keeper_left();
void t_t215_refund_keeper_unknown_paid();
void t_t215_announced_prediction_measured();
void t_t215_first_ticket_claimable();
void t_t1b42_keep_unmeasured();
void t_t1b42_claim_ticket0();
void t_t1b42_gate_names();
void t_t1b4r_keeper_pick_cheapest_affordable();
void t_t1b4r_cats_parse();
void t_m16_direct_until_full();
void t_m16_latest_keeps_newest_per_subject();
void t_m16_latest_keeps_reliability();
void t_m16_unreliable_passes_the_line();
void t_t1226_resend_wait();   /* suite_part4.cpp: ENet's wait before a resend ends at 2 s; a dead line still closes */
void t_t1226_line_full();   /* suite_part4.cpp: when a line is full, and what positions may take of it */
void t_t1226_positions_take_turns();   /* suite_part4.cpp: positions on a full line, newest per person, in turn */
void t_t1226_slow_line();   /* suite_part4.cpp: the line model, four lines, the old rule beside the new */
void t_t1226_far_end_stands_still();   /* suite_part4.cpp: a game with long frames never makes its line full */
void t_t1226_full_line_let_go();   /* suite_part4.cpp: a full line that becomes good is let go, and does not go on and off */
void t_t1226_busy_town();   /* suite_part4.cpp: a busy town on 1 Mbit/s - positions first, health states in their own turn */
void t_t1226_line_wiring();   /* suite_part4.cpp: both ends feed it */
void t_m16_must_deliver_never_dropped();
void t_m16_classify();
void t_m16_link_gone_and_edges();
void t_m16_drain_before_disconnect();
void t_m13_budget_is_enet_fragment_limit();
void t_m13_round_trip_in_order();
void t_m13_single_goes_as_itself();
void t_m13_split_at_budget();
void t_m13_large_goes_alone_after_open();
void t_m13_lanes_never_mix();
void t_m13_handshake_alone();
void t_m13_decode_refuses_whole();
void t_m13_saved_bytes();
void t_m13_clear_counts_open();
void t_m14_deferred_events_in_order();
void t_filename_non_ascii_distinct();
void t_filename_earlier_carry_decide();
void t_filename_earlier_carry_folder();
void t_filename_earlier_carry_guards();
void t_filename_earlier_line_read_once();
void t_index_lines_read_counts();
void t_filename_earlier_carry_ticks();
void t_record_walk_rereads_stale();
void t_filename_long_ids_bounded();
void t_m14_gate_key_is_the_file_name();
void t_m14_loop_and_writer_per_file_order();
void t_t164_show_road_decisions();
void t_t338_ai_take_one_shows();
void t_t969_take_access_gate();
void t_t969_gate_decide();
void t_t1370_owner_only_gaps();   /* T-1370: a stranger's pick-lock order on a chest or a door, and a take with no owner known / a stale area map */
void t_t1704_owner_only_blows();   /* T-1704: who may damage a player's wall, door or gate, the smash orders, the menu filter, both hit hooks and the bash step ask first */
void t_t1199_owner_away();   /* T-1199: Owner only with the owner away - the gate table, the window move, the door, the call sites */
void t_t338_f2_holder_split_absorbed();
void t_t338_f3_absorb_moves_to_its_take();
void t_shop_refusenext_answers_the_named_verdict();
void t_t290_avail_words();
void t_t290_relay_settle_rule();
void t_t290_relay_line();
void t_t290_file_version_and_debug_text();
void t_t306_orphan_hold();
void t_m5a_live_up_round_trip();
void t_m5a_live_down_round_trip();
void t_m5a_live_length_mismatch_refused();
void t_m5a_live_world_excludes_the_origin_and_the_lobby();
void t_m5a_live_slot_route();
void t_m5a_live_area_is_refused_until_m6();
void t_m5a_live_lobby_connection_has_no_slot();
void t_m5a_relay_peer_is_never_a_transport_id();
void t_p25f2_insidewire_roundtrip();
void t_p25f2_inside_verdict();
void t_t693_name_freeze_at_publish();
void t_t693_lookup_by_name_twins();
void t_t693_near_refuses_other_name();
void t_t693_rebind_after_address_change();
void t_t693_table_overflow();
void t_t693_reason_by_gone_memory();
void t_t693_dead_name_never_rebinds();
void t_t693_rebind_pile_by_height();
void t_t693_bare_key_reaches_named();
void t_t693_address_swap();
void t_t693_orphan_expiry();
void t_t693_name_for_check();
void t_t1129_stale_name_after_catchup();
void t_t1129_drop_pick_pile();
void t_t1129_rebind_then_forget();
void t_t693_kept_id_match();
void t_t693_nearest_pair_first();
void t_t693_more_than_16_twins();
void t_t693_id_kind_wire();
void t_t693_catchup_pairs_named();
void t_t693_reason5_never_removes();
void t_p105g_pick_took();
void t_p105g_ask_action();
void t_p105g_settle_action();
void t_p105g_reask_and_due();
void t_p105b2_trailers();
void t_p105b2_absorb();
void t_p105b2_serve_step();
void t_t159_box_to_box();
void t_p105b2_land_plan();
void t_p105b2_answer_action();
void t_p105b2_how_at_drop();
void t_p105b2f1_hold_row_done();
void t_p105b2f1_late_answer();
void t_p105b2f1_scenario_land_overtakes_hold();
void t_p105b2f1_room_for_hold();
void t_p105b2f2_ground_drop_next();
void t_p105b2f2_answer_final();
void t_p105b2f2_hold_pre_step();
void t_p105b2f2_scenario_land_back_overtakes_hold();
void t_p105b2_scenario_reask_once();
void t_p105b3_publish_at_pickup();
void t_p105b3_deferred_remove();
void t_p105b3_back_add_after_give();
void t_p105b3_split_count_publish();
void t_p105b3_scenario_carries();
void t_p105b3_split_drop_road();
void t_p105b3_merged_give_split();
void t_t1614_give_fills_stack();
void t_t1614_give_fills_stack_refused();
void t_t1614_give_swap();
void t_t1614_give_full_merge();
void t_t1614_rest_is_split();
void t_t1614_given_units_in_base();
void t_t1614_wiring();
void t_t1614_every_end_sums();
void t_t1614_drop_rows();
void t_t1614_yes_step();
void t_t1184_own_lift_in_air();
void t_t1184_lift_holds_record();
void t_t1184_edge_place_road();
void t_t1079_units_moved();
void t_t1079_applies();
void t_t1079_give_whole_stack();
void t_t1079_give_part_stack();
void t_t1079_give_onto_stack();
void t_t1079_give_spread();
void t_t1079_take_whole_stack();
void t_t1079_take_part_and_onto();
void t_t1079_take_merged_last_unit();
void t_t1079_take_merged_shift_click();
void t_t1079_drag_merged_take();
void t_t1266_revert_arm();
void t_t1266_take_ending();
void t_t1266_lower_published();
void t_t1266_refund_and_fallback();
void t_t1266_wiring();
void t_t1266_undofail_lever();
void t_t1266_undo_cell_rule();
void t_t1079_give_merged_source_stays();
void t_t1079_mismatch_back();
void t_t1079_not_this_road();
void t_t1079_back_conservation();
void t_t1079_guards();
void t_t1079_net_split_take();
void t_t1079_net_merge_give();
void t_t1079_net_not_paired();
void t_t1079_net_grouping();
void t_t932_net_split_give();
void t_t932_net_split_not();
void t_t932_review_fold();
void t_t932_recheck_fold();
void t_t1079_net_job_role();
void t_t1079_net_refusal_units();
void t_p105b3_scenario_split_give();
void t_m7bs4f1_talk_same_player();
void t_m7bs4f1_door_gen_by_player();
void t_m7bs4f1_side_road_three_games();
void t_p105g_rest_and_shortfall();
void t_p105g_f1_repeat_clock();
void t_p105g_f1_ring_room();
void t_p105g_f1_own_drop_and_cap();
void t_p105g_f1_take_back_rank();
void t_p105g_f2_ground_escrow();
void t_p25f2_inside_send_due();
void t_p25f2_inside_on_live_road();
void t_m7a_announce_decide_reannounces_gained_reporter();
void t_m7b_addr_route_owner_slot();
void t_m7b_addr_groups_and_whitelist();
void t_m7b2_item_addr_decide();
void t_m7b2f1_asked_set();
void t_m7b2f1_items_wait_for_world();
void t_m11flip_world_door();
void t_m11flip_name_slave_hire_roads();
void t_m7b4_side_roads();
void t_m7b4f2_build_addr();
void t_m7b2_item_confirm_wrong_sender();
void t_m7b2_item_move_not_owner();
void t_m7b_fold1_live_slot_not_in_world();
void t_m7b_fold1_prison_refuses_earlier_asker();
void t_m7b_fold1_no_owner_counts_once();
void t_m7a_char_stream_one_road();
void t_m7a_char_stream_types_and_routes();
void t_m7a_char_area_target_names_the_sector_left();
void t_m7a_relayed_stream_owner_gate();
void t_m7a_relayed_move_is_a_level();
void t_m7af_char_road_follows_the_peer_proof();
void t_m7af_relpeer_ok_learnt_for_two_in_world_games();
void t_m7af_reconnect_sweep_withdraws_what_was_not_resent();
void t_m7a2_sweep_only_what_the_owner_was_asked();
void t_m7a2_sweep_keeps_a_handover_in_flight();
void t_m7a2_owner_moved_rule();
void t_m7a2_world_road_ask_held_until_in_world();
void t_m7a2_move_held_until_its_state();
void t_move_hold_expiry_books_at_latest_spot();
void t_lost_book_takes_a_held_uid();
void t_spawn_not_kept_is_booked();
void t_one_road_per_uid();
void t_m7a2_ask_timeout_and_dedup();
void t_m7a2f_owner_moved_owed_and_announced();
void t_m7a2f3_owner_moved_road_gate();
void t_m7a2f_claims_for_not_asked_and_expired_copies();
void t_m7a2f_claim_conflict();
void t_m7a2f_expired_marks_withdrawn_and_not_asked_restored();
void t_m7a2f_ask_list_reset_per_link();
void t_m7a2f_missed_stamp_one_off_only();
void t_m7a2f2_silent_owner_keeps_its_copies();
void t_m7a2_missed_stamp();
void t_m7af_relayed_spawn_owner_gate();
void t_m5b_relayed_owner_slot_accepted_other_refused();
void t_m5b_record_before_slot_known();
void t_p25f1_request_only_to_session_peer();
void t_m5b_player_keys_never_alias();
void t_m5b_relation_pair_owner_slot();
void t_m5bf1_link_gen_after_batch();
void t_m5a_live_sender_is_the_notebooks_stamp();
void t_m6_area_route_right_games_only();
void t_m6_area_margin_and_crossing();
void t_m6_area_target_wire();
void t_m6_area_dilate_edges();
void t_m6_area_slots_past_32();
void t_m6_catchup_newly_and_intersect();
void t_m6_catchup_wire();
void t_m8_peer_gone_select_only_that_slot();
void t_m8_two_roads_remove_each_uid_once();
void t_m8_player_gone_wire();
void t_m8f1_take_pending();
void t_m8f1_mask_bits();
void t_m9_seat40_survives();
void t_m9_rekey_3_to_9();
void t_m9_wire_slot40000();
void t_m9_seat_assign_257();
void t_m9f1_row_varlen();
void t_m9f1_pending_unlisted_dropped();
void t_m9f1_pending_expires();
void t_m9f1_restart_sequence();
void t_m8f1_skip_session_peer();
void t_m11s3_closing_live_origin();
void t_m11s3_operator_gone();
void t_m11s3_source_priority();
void t_m11s3_road_local_never_dispatched();
void t_m11s3f1_world_road_joiner();
void t_m11s3f1_host_seen_road_switch();
void t_m11s3f2_closing_live_episode();
void t_m8f1_hold_rule();
void t_m6_road_local_inner_types();
void t_m6f1_catchup_rejoin_window();
void t_m5af1_one_delivery_per_destination();
void t_m5af1_answer_goes_back_the_road_it_came();
void t_m5af1_world_except_and_world_target();
void t_m5af2_peer_relay_book();
void t_m5af2_relsync_payload();
void t_m11c1_presence_decide();
void t_owner_in_world_eaten_copy();
void t_m11c1_tiebreak_three_games();
void t_m11c2_arrival_diff();
void t_m11c2_link_merge();
void t_t456a_counterpart_edges();
void t_m11c2_two_player_equivalence();
void t_m11c2f1_relink_after_outage();
void t_m11c2f1_fresh_record_beyond_link();
void t_build_sender_slot_now();
void t_others_in_world_beyond_link();
void t_ctx_key_faction();
void t_ctx_split_follow_row();
void t_player_gone_takes_row();
void t_hire_done_to_every_game();
void t_t1600_recruit_squad_faction();
void t_stale_drop_and_sweep();
void t_reach_any_and_one();
void t_round_target_for_arrival();
void t_door_unsent_reoffer();
void t_m11c2f1_rebind_and_holds();
void t_m11a_stage_steps();
void t_m11a_join_load_allowed_table();
void t_m11a_live_dest_title_never();
void t_m11a_roster_round_trip();
void t_m11a_live_proto_decide();
void t_m11a_hello_tail_and_join_stage_wire();
void t_m11c5_in_world_resend();
void t_m11c5_presence_world_road_outage();
void t_m11c5f1_load_refused_connected();
void t_join_hold_operator_only();
void t_join_hold_started_by_roster();
void t_join_hold_dropped();
void t_t313_feed_wire_roundtrip();
void t_t313_feed_wire_malformed();
void t_t313_feed_forward_truth_table();
void t_t313_feed_ask_decision();
void t_t313_feed_paging_converges();
void t_t313_feed_end_marker_arms_once();
void t_address_bindings_fit();
void t_t985_feed_held_once();

/* suite_part5.cpp */
void t_t985_held_ground_box_full();
void t_t985s2a_ring_math();
void t_t985s2a_classify();
void t_t985s2a_ledger_index();
void t_t985s2a_first_areas();
void t_t985s2b_area_done_wire();
void t_t985s2b_area_keys();
void t_t985s2b_area_done_stale();
void t_t985s2b_area_settled_other_pending();
void t_t985s2b_marker_then_area_done();
void t_t985s2b_all_equals_old();
void t_t985s2b_sibling_clear();
void t_t985s2b_server_sends_area_done();
void t_preload_aoi_ring();
void t_preload_aoi_choose();
void t_t346_wire_roundtrip();
void t_t346_want_rule();
void t_t346_index_walk_pages();
void t_t346_flow_fetches_exactly_the_newer();
void t_t346_wait_exit_rule();
void t_t1279_wait_rule(); void t_t1279f_refuse_restart_cap(); void t_t1279_refused_save_fault(); void t_t1279_answer_line();   /* T-1279 (owner 1580 a); T2290 */
void t_t346f1_fetch_cut_by_bytes();
void t_t346f1_position_only_not_current();
void t_t313f1_gone_reaches_unsubscribed();
void t_t313f1_seq_rises_within_a_link();
void t_t313f1_begin_and_off_gates();
void t_t336_launches_start_apart();
void t_t336_repeat_same_launch_still_recognised();
void t_t172_footprints_overlap();
void t_t172_row_visibility();
void t_t172_restore_blanked();
void t_t172_null_stale();
void t_t172_review_decisions();
void t_t172_owner_add_over_stale();
void t_t336_serial_take_skips_zero();
void t_t313f1_page_caps();
void t_t327_effect_wire();
void t_t327_detour_cases();
void t_t327_owner_validation();
void t_t327_accumulate_flush();
void t_t327_stop_rules();
void t_t327_routing();
void t_t329_ko_wire();
void t_t329_ko_decisions();
void t_houses_b2();
void t_p18f1_fold();
void t_p18f2_rebuild_hold();
void t_t492_rebuild_restore();
void t_t805_remake_choose();
void t_p18_owner_change_rule();
void t_pp7_list_hides_only_stamped_on_kenshi_lists();
void t_pp7_continue_choice();
void t_t650_area_receiver_order();
void t_t650_area_receiver_hold();
void t_t650_engine_keeps_at();
void t_t1008_standin_keep_check();
void t_t1356_lent_keep_check();
void t_t1356h_lent_moves();
void t_t1356h_give_back();
void t_t1356h_wiring();
void t_t1008_lost_standin_rows();
void t_t650_area_receiver_keeps();
void t_t650_announce_hold();
void t_t650_retire_withdraw_not_mine();
void t_a1b2_adopt_decide();
void t_a1b2_ring_pick();
void t_a1b2_release_step();
void t_a1b2_giver_settle();
void t_a1b2_release_codecs();
void t_a1b2_scenarios();
void t_a1b2f2_fold2();
void t_a1b2f1_fold1();
void t_a1b2f3_fold3();
void t_a1b1_world_first_route();
void t_a1b1_fold1();
void t_a1b1_roster_hash();
void t_a1b1_roster_check_due();
void t_a1b1_roster_answer_for();
void t_a1b1_roster_apply();
void t_a1b1_dual_run_and_leader();
void t_a1b1_receipts();
void t_a1b1_orphan_copy();
void t_a1b1_codecs();
void t_a1b1_scenario_t810_lost_unloads();
void t_a1b1_scenario_welcome_pending();
void t_a1b1_scenario_restarted_owner_gen0();
void t_a1b1_scenario_wipe_and_orphans();
void t_a1b1_scenario_conflict_bounded();
void t_t417_log_copy_names();
void t_t879_log_budget();
void t_t879_log_part_names();
void t_t879_log_ceiling();
void t_t879_drift_disagrees();
void t_t910_first_lines();
void t_t910_line_keep();
void t_t879_budget_cut_first();
void t_t461_approved_words();
void t_t461_description_rule();
void t_t461_ip_scrub();
void t_t461_id_scrub();
void t_t461_deflate_round_trip();
void t_t461_crc_join();
void t_t461_segments();
void t_t461_pack_log_and_cap();
void t_t461_budget_order();
void t_t835_budget_floor_zero_same();
void t_t835_budget_field_case();
void t_t835_budget_floor_shares();
void t_t838_budget_server_log();
void t_t835_budget_left_out();
void t_t461_zip_and_upload();
void t_t461_send_outcome();
void t_t461_crash_file_rule();
void t_t651_crash_launch();
void t_t651_earlier_log_order();
void t_t461_nearby_messages();
void t_t461_answer_manners();
void t_t1401b_nearby_reply();   /* T-1401 step 2b: LOG_REPLY, the asked game's queue, the wait and the note */
void t_t53_upnp_text_and_start();
void t_t1158_router_owner();
void t_t53_routerport_cfg_key();
void t_t53_upnp_find_and_existing();
void t_t510_internet_address();
void t_t346_place_input_height();
void t_t1429_camp_outdoor_y();
void t_t346_record_file_names();
void t_t53_upnp_worker_steps();
void t_t597_home_adapter_pick();
void t_t631_game_vpn_find();
void t_t597_ssdp_answers();
void t_t597_device_description();
void t_t597_soap();
void t_t597_pcp_natpmp();
void t_t597_routes_and_lease();
void t_t597_fold_safety();
void t_t490_world_id_text();
void t_t490_welcome_id_round_trip();
void t_t490_identity_decide_sweep();
void t_t490_key_field8();
void t_t490_scan_two_same_name_worlds();
void t_t490_store_names_by_id();
void t_t714_permanent_delete();
void t_t490_welcome_remade_refused();
void t_t490_joined_dir_choice();
void t_t429_format_decide();
void t_t490_t429_words();
void t_t490_fold_decisions();
void t_t490_queue_merge_older_first();
void t_t490_lobby_folder_format();
void t_t414_world_leftovers();
void t_nametag_level_of_relation();
void t_nametag_worse_of_two();
void t_nametag_colours();
void t_nametag_outline();
void t_playerstab_tab_place();
void t_playerstab_rows();
void t_playerstab_bottom_and_press();
void t_playerstab_first_row();
void t_playerstab_words();
void t_give_last_character();
void t_playerstab_their_notices();
void t_playerstab_notice_book();
void t_playerstab_notice_putback();
void t_playerstab_ally_flag();
void t_slotwire_carried_faction();
void t_playerstab_lever_parse();
void t_t546h_bottom_line();
void t_t546h_boxes();
void t_t546h_message_lines();
void t_t546l_invite_refused_lines();
void t_t546l_invitation_ended();
void t_t546l_not_invitable_note();
void t_t546l_away_disband_box();
void t_t546l_research_lines();
void t_t546l_level_book();
void t_t546l_level_game();
void t_t546h_fold_rules();
void t_t546s_research_sound();
void t_t546h_rows_and_lever();
void t_nametag_caption();
void t_uidslots_fill_refuses_then_forget_frees_a_slot();
void t_uidslots_remove_keeps_colliding_run_findable();
void t_uidslots_churn_never_fills_and_never_reads_a_forgotten_value();
void t_uidslots_ownership_change_never_reuses_a_stale_value();
void t_titleart_cover_crop();
void t_titleart_rows_and_note();
void t_titleart_menu_column();
void t_cursor_boxarg();
void t_pausemenu_kenshi_layout_outside_multiplayer();
void t_pausemenu_closed_up_in_multiplayer();
void t_pausemenu_order_and_reopen_never_move_twice();
void t_pausemenu_refuses_rows_out_of_order();
void t_pausemenu_open_step();
void t_pausemenu_single_player_untouched();
void t_pausemenu_worlds_in_one_launch();
void t_pausemenu_put_back_leaves_moved_rows();
void t_pausemenu_single_player_wiring();
void t_pausemenu_hosting_row();
void t_pausemenu_multiplayer_row();
void t_pausemenu_save_game_row();
void t_pausemenu_foreign_none_is_todays();
void t_pausemenu_foreign_below_resume();
void t_pausemenu_foreign_between_rows();
void t_pausemenu_foreign_before_record();
void t_pausemenu_foreign_hosting_leaves();
void t_pausemenu_foreign_put_back();
void t_pausemenu_foreign_side_buttons();
void t_pausemenu_foreign_far();
void t_pausemenu_foreign_checked_each_frame();
void t_pausemenu_foreign_720();
void t_pausemenu_foreign_twice_moves_nothing();
void t_pausemenu_foreign_wiring();
void t_import_refused_in_a_running_world();
void t_worldsaveui_words();
void t_worldsaveui_outcomes();
void t_worldsaveui_presses();
void t_worldsaveui_fits();
void t_tagcfg_read_write();
void t_addrlookup_sites_and_answers();
void t_netaddr_presses_and_answers();
void t_t556_fallen_round_trip();
void t_t556_fallen_list_keeps_forty();
void t_t556_fallen_squad_choice();
void t_t556_fallen_road();
void t_t556_fallen_size_edges();
void t_t556_fallen_v2_row();
void t_t556_place_rules();
void t_t556_fallen_wire();
void t_t556_fallen_book_file();
void t_t556_fallen_table_apply();
void t_t556_fallen_reconcile();
void t_t556_unique_bring_back();
void t_t556_fallen_protocol_74();
void t_t556_fee_price();
void t_t556_fee_options();
void t_t556_back_rows();
void t_t556_count_alive();
void t_t556_table_worst_fits();
void t_t556_tab_rows();
void t_t556_tab_price_lines();
void t_t556_tab_box_and_lines();
void t_t556_tab_states();
void t_t556_tab_fold1();
void t_t556_count_alive_names();
void t_t556_died_marks();
void t_t546_team_wire_round_trip();
void t_t546_team_three_members();
void t_t546_team_refusals();
void t_t546_team_offline_removal();
void t_t546_team_expiry_and_disband();
void t_t546_team_accept_refusals();
void t_t546_team_size_limits();
void t_t546_team_owed_limit();
void t_t546_team_founder_ends();
void t_t546_team_load_edges();
void t_t546_team_profile_deleted();
void t_t546h_profile_deleted_last();
void t_t546h_decline_wait();
void t_t546_team_inbox();
void t_t546c_prejoin_snapshot();
void t_t546c_record_seed_delta();
void t_t546c_record_stance_side();
void t_t546c_departure_both_sides();
void t_t546i_departure_stance();
void t_t546c_record_wire_and_file();
void t_t546c_game_rules();
void t_t546c_fold1();
void t_t546i_fold1();
void t_t546b_teammates_and_index();
void t_t546b_pin_start_end();
void t_t546b_tag_look();
void t_t546b_member_access();
void t_t546b_notice_names();
void t_t546b_box_stub();
void t_t546b_players_tab_teammate();
void t_t546d_union_decide();
void t_t546d_wire_and_file();
void t_t546d_game_rules();
void t_t546d_fold1();

/* suite_part6.cpp */
void t_t546c_fold3();
void t_t546c_npc_entry_roads();
void t_t563_written_pair();
void t_t563_forward_roads();
void t_t573_simulation_held();
void t_t573_hold_shift();
void t_t573_shift_clock();
void t_t573_window_counts_running_frames();
void t_t573_hold_shift_sec();
void t_t573_shift_since();
void t_t573_rearm_schedule();
void t_t573_rearm_bound();
void t_t918_goal_refill_queue();    /* T-918 fold 1: a take is queued once; a full queue refuses */
void t_t918_goal_refill_decide();   /* T-918 fold 1: the safe point's decision - drop / keep / refill / retry / fail */
void t_t918_goal_refill_retry();    /* T-918 fold 1: after the fill - done / fail / bounded retry, never run twice */
void t_t918_goal_refill_wiring();   /* T-918: the setupAI rows, the take queues, the K2 safe point fills, the REPORT tokens */
void t_t986_giveup_lift_rule();
void t_t986_giveup_lift_moving_owner();
void t_t986g_floor_judge_due();
void t_t986g2_floor_place_copy();
void t_t986s_place_hold();
void t_t986_giveup_lift_standing_bound();
void t_t580_note_role();
void t_t580_holds();
void t_t580_pending_combinations();
void t_t580_rerun_keep();
void t_t580_ask_area();
void t_t580_kept_bound();
void t_t1099_creation_ask();
void t_t1099_park_stays();
void t_t580_town_answer();
void t_t580_log_due();
void t_t587_placeable();
void t_t587_note_role_placer();
void t_t587_town_people();
void t_t587_place_now();
void t_t587_counter_floor();
void t_t593_faction_key();
void t_t593_faction_lookup();
void t_t593_faction_rekey();
void t_t594_zone_sector();
void t_t594_normalise_same();
void t_t594_sources();
void t_t595_repeat_spawn();
void t_t595_far_unloaded();
void t_t595_stale_keep();
void t_t595_fresh_sample();
void t_t596_first_sighting();
void t_t596_key_sector();
void t_t1141_door_events();
void t_t36p_owner_kept_match();
void t_t596_gen_forget();
void t_t596_giveup_rearm();
void t_t596_held_evict();
void t_t596_reload_sequence();
void t_t596_report_decision();
void t_t596_word_refind();
void t_t596_word_line_budget();
void t_t596_held_victim();
void t_t593_position_key();
void t_t586_resend_wire();
void t_t586_owner_verdict();
void t_t586_lost_book();
void t_t586_lost_look();
void t_lost_spot_kept();
void t_t834_lost_again_waits();
void t_t735_lost_backoff();
void t_t735_lost_keep_edge();
void t_t735_lost_book_room();
void t_t586_lost_arrive();
void t_t586_stale_row();
void t_t595_ko_pose_left_to_engine();
void t_t540_ko_pose_log();
void t_t601_held_ko_timer();
void t_t619_town_table_wire();
void t_t619_price_legs();
void t_t619_shop_req_legs();
void t_t632_npc_squad_writer();
void t_t587_sleep_pos_publish();
void t_steamlink_split_sizes();
void t_steamlink_split_interleave();
void t_steamlink_split_malformed();
void t_steamlink_log_facts();
void t_steamlink_linger_buffer();
void t_steamlink_send_rate();
void t_steamlink_hide_ids();
void t_steamlink_relaytest_cfg();
void t_steamfriends_connect_roundtrip();
void t_steamfriends_presence_keys();
void t_steamfriends_list_line();
void t_t290s4b_invite();
void t_steamlink_listen_verdict();
void t_steamlink_listen_table();
void t_steamlink_relaytest_many_cfg();
void t_t290s2_steam_address();
void t_t290s2_route();
void t_t290s2_bridge_want();
void t_t290s2_backpressure();
void t_t290s2_bridge_fold();
void t_t290s2_joiner_wait();
void t_t290s2_cfg_keys();
void t_t602_utf8_utf16();
void t_t602_squad_key_unicode();
void t_t602_utf8_boundaries();
void t_t602_long_cyrillic_path();
void t_t636_empty_town();
void t_t612_world_keep();
void t_t612_world_keep_moves();
void t_t612_welcome_person_round_trip();
void t_t612_welcome_person_decide();
void t_t36_reset_world();
void t_t36_reset_split();
void t_t36_reset_carry();
void t_t36_byid();
void t_t36_import_gate_redecide_delete();
void t_t676_wake_load_road();
void t_t605_store_gate();
void t_t653_copy_decay_pin();
void t_uniq_first_sight_alive();
void t_uniq_elsewhere_set();
void t_uniq_dead_set();
void t_uniq_dup_decide();
void t_uniq_member_verdict();
void t_t625_chat_wire();
void t_t625_chat_words();
void t_t625_chat_tab();
void t_t625_chat_search();
void t_t625_chat_ring();
void t_t625_chat_fade();
void t_t625_chat_cfg();
void t_t625_chat_layout();
void t_t1723_first_place();   /* the chat's first place, above Kenshi's character panel */
void t_t1723_bar_shows();
void t_t1723_colours();
void t_t1723_opacity();
void t_t1723_recall();        /* the arrows' own last sent lines; never one that may hold a password */
void t_t1723_wiring();
void t_t815_chat_sounds();
void t_rk1_hook_guard_pins();
void t_t815_chat_sound_pins();
void t_t625_chat_plan();
void t_t625_chat_utf8();
void t_t625_chat_accept();
void t_t625_chat_pins();
void t_t606_gone_take_over();
void t_t606_session_end_rows();
void t_t657_return_check();
void t_t668_unload_route();
void t_t607_cage_ask_step();
void t_t607_prison_in_keeps_first_at();
void t_t2051_cage_own_word_on_hand_over();
void t_t1613_cage_move_decide();
void t_t1613_cage_move_plan();
void t_t1613_cage_hands_off();
void t_t1613_cage_step_settled();
void t_t1613_cage_return_plan();
void t_t1613_cage_move_wiring();
void t_t1613_bed_move_rule();
void t_t1613_bed_move_wiring();
void t_t724_bed_own_step();
void t_t607_treat_ask_step();
void t_t607_treat_confirmed_by();
void t_t702_treat_part_decide();
void t_t702_treat_added_after_send();
void t_t702_treat_source();
void t_t677_talk_purse();
void t_t677_purse_after_act();
void t_t898_talk_rank();   /* T-898 */
void t_t676_dup_report();
void t_t599_pace_decide();
void t_t599_pace_burst();
void t_t599_pace_held();
void t_t599_pace_subjects_encoders();
void t_t599_pace_sender_scope();
void t_t599_pace_handover_first();
void t_t694_record_pos_order();
void t_t599_pace_order_through_held();
void t_t700_mod_version();
void t_t599_carry_collapse_in_place();
void t_t599_carry_pops_forgotten();
void t_t599_carry_collapse_after_pop();
void t_t599_pump_stop_rule();
void t_t599_pumplink_no_front_insert();
void t_t290s3a_sha_hmac_pbkdf2();
void t_t290s3a_access_decide();
void t_t290s3a_access_parse();
void t_t290s3a_lockout();
void t_t290s3a_steam_id_trust();
void t_t290s3a_refusal_words();
void t_t290s3b_password_screen();
void t_t290s3a_lock_forget();
void t_t290s3a_export_auth();
void t_t424_floor_place_gap();
void t_t424_floor_strikes();
void t_t424_floor_nan();
void t_t730_font_guard();
void t_t36_joiner_carry();
void t_t36b1_position_key();
void t_t779_fold_keys();
void t_t36b1_area_extract();
void t_t36b1_kept_list_round_trip();
void t_t36b2_wire();
void t_t36b2_decisions();
void t_t36gaps_fold4();
void t_t36gaps_fold3();
void t_t36b2_state_file();
void t_t36b2_record_holds();
void t_t36b2b_local_frame();
void t_t36b2b_game_steps();
void t_t36b2_merge();
void t_t36b2_settle_and_items();
void t_t36b2_merge_parts();
void t_t36b2_host_missing();
void t_t36_echo_match();
void t_t36g_packs_doors_extract();
void t_t36g_list_format2();
void t_t36o_outposts();
void t_ownpark_decisions();
void t_bagnest_moves();
void t_bagnest_wire();
void t_t36o_outposts_fold();
void t_t36o_outposts_keys();
void t_t36r_outposts_near();
void t_t36r_outposts_fold();
void t_t36g_state_broken();
void t_t36g3_own_state();
void t_t36_merge_logs();
void t_t36g_prod_bar_none();
void t_bagnest_push_partner();

/* suite_part7.cpp */
void t_key_height_into_offset();
void t_t609u_rekey_act();
void t_t609u_rekey_queue();
void t_t936_wake_queue();
void t_t936_wake_verdict();
void t_t799_money_known();
void t_t799_keeper_repair();
void t_t801_sell_no_room();
void t_t799_money_load_rule();
void t_t799_record_money();
void t_t1385_record_anchor();
void t_t799_holder_restock();
void t_t799_money_list();
void t_t805_dismantle_gate();
void t_t798_has_reasons();
void t_t798_keyless_live();
void t_t798_note_holds();
void t_t798_repair();
void t_t798_town_gate();
void t_t798_group_fault();
void t_t798_owed_files();
void t_t1090_reopen_decide();
void t_t1367_reopen_never_lived();
void t_t804_portrait_hold();
void t809_lever_window_pick();
void t1170_spawncontainer_word();
void t809_editorstate();
void t_t831_window_guard();
void t_t1230_trade_window_guard();
void t_t761_twin_sleep();
void t642_deleted_mark_floor();
void t642q_writer_lift_and_new_faction_block();
void t642_other_block_counter_moved();
void t642_renamed_faction_keeps_floor();
void t642_npc_name_clash();
void t850_squad_origin();
void t850_load_age_lift();
void t876_hb_writer();
void t_t871_limbtest_level();
void t_t871_limb_level_wire();
void t_t1045f1_piece_fold();
void t_t1045f3_writer_gate();
void t_t1045f4_writer_events();
void t_t1045f5_refused_inputs();
void t_t1045b_piece_apply();
void t_t1047_piece_live();
void t_t1047b_live_misses();
void t_t1045b2_piece_rules();
void t_t1045b3_piece_seen();
void t_t1045b4_piece_seen_area();
void t_t1045b5_piece_seen_load();
void t_t1045b6_piece_own_make();
void t_t1045f2_piece_answers();
void t_t889_handrec_round_trip();
void t_t889_holds_after_load();
void t_t889_verdict();
void t_t889_freeze();
void t_t889_writer_hold();
void t_t889_actions();
void t_t889_file_cap();
void t_t1181_unread_side();
void t_t1181_handtest_lever();
void t_t1181_busy_bound();
void t_t889f1_holder_state();
void t_t889f1_settle_retry();
void t_t889f1_parks();
void t_t889f2_match();
void t_t889f2_remove_wait();
void t_t889f2_ground_holder();
void t_t889f2_char_route();
void t_t889f2_parked_consumed();
void t_t889f3_char_id();
void t_t889f3_placed();
void t_t889f3_ground_order();
void t_t1039_ground_exact_item();   /* T-1039: a ground hand-over line removes only its own item (hovground.h) */
void t_t889f3_search_before_rebuild();
void t_t889f4_late_take_line();
void t_t889f4_holder_look();
void t_t889f4_receiver_wide();
void t_t889f4_own_square_first();
void t_t889f5_durable();
void t_t889f5_closed_road();
void t_t889f5b_taker_closed();
void t710_scan_owners();
void t710_foreign_verdict();
void t710_fence();
void t710_fence_roster();
void t710_squad_kind();
void t_t609_zone_stamp();
void t_t609_zone_holder();
void t_t609_walk_drop();
void t_t609_area_holder_rule();
void t_t609_zone_recv_holder();
void t_t609_held_sender();
void t_t609_zone_kept_adopt();
void t_t1322_last_holder_save();   /* T-1322: the last game in charge saves the area it leaves; the first leaver's late save is held back */
void t_t1391_latewriter_load_time();
void t_t1351_landed_time_sets();
void t_t1391f_upload_loaded_own();   /* T-1391 F1848: an own upload of the very copy loaded here makes the loaded-from note this game's own write */
void t_t1351_refused_diff_line();
void t_t1391d_own_work();
void t_t609_gone_guard();
void t_t923_build_near_town();
void t_t923_town_pick_takes_mate();
void t_t923_place_town_tail();
void t_t906_pick_walk_and_draw();
void t_t906_pick_find_list_and_pass();
void t_t985_traffic_tally();
void t_t999_keep_decide();
void t_t999_fold1();
void t_t999_fold2();
void t_t966_plan_hold();
void t_t999_fold3();
void t_t1080_purge_emptied_destroy();
void t_t1080_fold1();
void t_t1080_fold3();
void t_t1080_fold4();
void t_t1080_fold5();
void t_t1084_copy_gate();
void t_t999_server_and_retire();
void t_t999_birth_wire();
void t_t772_shop_record();
void t_t772_shop_gate();
void t_t1098_shop_park();
void t_t772_shop_after_run();
void t_t1662_shop_far_date();
void t_t1662_other_far_dates();
void t_t772_shop_money();
void t_t1475_held_money();
void t_t1475_home_money();
void t_t1283_made_here_money();
void t_t1283_made_here_wiring();
void t_t1283_no_figure();
void t_t1283_home_figure();
void t_t1283_no_figure_wiring();
void t_t772c_holder_cancel();
void t_t772c_goods_undo();
void t_t772c_durable_undo();
void t_t1018_setup_restock();
void t_t1018_keeper_unknown_money();
void t_t986_window_drift_bound();
void t_t986f1_close_kind();
void t_t1470_window_v042_road();   /* T-1470: the fight window back on v0.4.2's road (the AI walks the copy; the close places it 2+ off) */
void t_t1422_nudge_floor();   /* T-1422 (owner 1868 a): the fight window's nudge keeps the copy on its own floor (attempt 7, owner 1878 a: the engine's short re-placement, the put-back, mode 2, wiring) */
void t_t937_kept_town_choice();
void t_t985c1_mirror_name();
void t_t985c1_table_round_trip();
void t_t985c1_table_refused();
void t_t985c1_row_check();
void t_t985c1f1_load_order();
void t_t985c1f1_stamp_pairing();
void t_t985c1f1_unnamed_drop();
void t_t985c1f1_name_clash();
void t_t985c1f1_reset_kept_mirror();
void t_t985c1f1_server_behind();
void t_t985c1f2_snapshot_whole();
void t_t985c2bf6_feed_complete();
void t_t985c1f2_seq_judge();
void t_t985c1f2_list_unclashed();
void t_t985c1f2_kept_beside();
void t_t985c1f3_refuse_named();
void t_t985_area_file_round_trip();
void t_t985_area_file_refused();
void t_t985_area_file_missing();
void t_t1175_area_file_save_list();
void t_t1175_area_list_union();
void t_t1175_save_list_kept();
void t_t1175_load_start_list();
void t_t922_template_sid_sender();
void t_t922_template_lookup_order();
void t_t926f2_camera_road_words();
void t_t926f2_spot_order();
void t_t926f2_spot_refusals();
void t_t926f2_view_and_limit();
void t_t1667_camera_road_rule();
void t_t1667_camera_road_wiring();
void t_t922_spawn_sid_roundtrip();
void t_t924f_town_move_decide();
void t_t1551_town_move_identity();
void t_t924f_fold1_refound_offmap_height();
void t_t924f_fold4_pending_link();
void t_t924f_fold2_refound_limits();
void t_t752_squad_held_by_member();
void t_t752_member_rows();
void t_t948b_squad_split_decide();
void t_t1552_copy_prisoner_package();   /* suite_part7.cpp: T-1552 the copy's split gives a caged or carried man the engine's prisoner package */
void t_t1304_own_pick();          /* suite_part7.cpp: T-1304 this player's own building and the engine's town pick */
void t_t1304_picked_step();       /* suite_part7.cpp */
void t_t1304_own_pick_wiring();   /* suite_part7.cpp */
void t_t1552_copy_package_joined();   /* suite_part7.cpp: T-1552 a caged or carried man joining a squad with others gets no prisoner package (the engine sets it only on a squad of his alone) */
void t_t1552_copy_addfail_unmake();   /* suite_part7.cpp: T-1552 a squad made for the split whose add failed is removed */
void t_t1552_copy_settings_made();   /* suite_part7.cpp: T-1552 the settings fills accept a squad made for the split */
void t_squad_split_hold();   /* suite_part7.cpp: the split's write - the new squad written after the old squad's write is stored or will not come, the world server's keep and owner rule */
void t_squad_split_store();   /* suite_part8.cpp: the split's write at the world server - the keep, the owner rule, the crash points */
void t_t948d_caged_duplicate();
void t_t948d_save_split_squad();
void t_t1047f_outpost_id_mint();
void t_t1047f_towns_file_ids();
void t_t1047f_link_apply_order();
void t_t1047f_hidden_rule();
void t_t1047f1_id_never_reused();
void t_t1047f1_link_owner_checked();
void t_t1047f1_own_piece_team_only();
void t_t1047f1_discovery_per_save();
void t_t1047f1_relink_power_event();
void t_t1047f1_link_mark_again();
void t_t1047f2_own_waits_for_team();
void t_t1047f2_own_check_events_only();
void t_t1047f2_failed_copy_once();
void t_t1047f2_failed_load_disarmed();
void t_t1047f3_town_event();
void t_t1047f3_gate_and_tick();
void t_t1047f3_load_and_save_wiring();
void t_t1455_town_carry();   /* T-1455: a piece's town change on its owner's game owes the own-piece check (the mod's move, the engine's merge 0x926190) */
void t_t940_anchor_fixed();
void t_t940_zone_verdict();
void t_t940_cursor_stub();
void t_t940f1_team_wait_and_unread();
void t_t940_cursor_act();
void t_t940_npc_behind();
void t_t1101_fight_name();
void t_t1101_fight_cap();
void t_t1101_swing_credit();
void t_t1101_swing_credit_hold();
void t1097_same_id_copy();
void t1097f_never_both_put_away();
void t1097f_bartender_and_late();
void t1097f_pair_partner_gone();
void t1097g_reported_case_record_yields_to_running();
void t1097g_same_kind_one_or_neither();
void t1097g_running_never_yields();
void t1097g_pair_guard_holds_asleep();
void t_townver_revision_rule();
void t_t1429_townver_holder();
void t_t1429_townver_held();
void t_t1498_class_fix();
void t_townver_key_and_gates();
void t_townver_ignore_standings();
void t_t1118_link_keep_window();
void t_t942_thing_classes();
void t_t942_thing_table();
void t_t942_thing_sites();
void t_t942_item_notice();
void t_t943_npc_sites();
void t_t943_npc_stub();
void t_t943_npc_call();
void t_t943_npc_list();
void t_t947_base_colours();          /* T-947 */
void t_t947_base_colour_sources();
void t_t947_fold1();                 /* T-947 fold 1 */
void t_t947_t1925_name();            /* T-947 T1925 fix 1 */

void t_t858_paid_refund();   /* T-858: a paid conversation never takes the money and gives nothing */
void t_t23_absent_owner_rules();   /* T-23 */
void t_t23_wiring();   /* T-23 */
void t_t1061_lock_record();   /* T-1061: a chest's lock on its box record */
void t_t1061_lock_rules();
void t_t1061_lock_msg();
void t_t1061_wiring();
void t_t860_cage_record();
void t_t860_cage_decide();
void t_t860_cage_wiring();
void t_t1552_cage_load_lay();   /* T-1552 */
void t_t1296_freed_take_out();   /* T-1296 */
void t_t1333_bldg_record();   /* T-1333 */
void t_t1333_bldg_decide();
void t_t1333_bldg_wiring();
void t_t1333_townhit_lever();   /* T-1333 TEST-ONLY buildtest townhit */
void t_t1333_fold1();   /* T-1333 fold 1 (the review's A-E) */
void t_t1333_door_health();   /* T-1333 fold 3 (owner 1083 a): a town door's health */
void t_t1333_fold4();   /* T-1333 fold 4: the fold 3 review's MED 1 / LOW 2 / LOW 3 */
void t_t1178_origin_spot();   /* T-1178: an own spot at the world origin is not a 'not held' answer */
void t_t1303_mark_list();   /* T-1303: the om3 mark's list, the overlay rule's branches, no mark -> the played flag */
void t_t1303_rebuild();   /* T-1303 item (2): the head fill, the rebuild decision, the roster with the rebuilt squad, the wiring */
void t_t1333_fold2();   /* T-1333 fold 2 (the re-check: one road, kept hits per wall, laid after the lay) */
void t_t1554_bldglive_format();   /* T-1554 (F2385 design c): the building record's LIVE part - format 2 round trip, what it carries, the world server's keep */
void t_bldgcraft_format();   /* a town crafting bench's craft section on its building record: bytes, cap, refusals, keep */
void t_bldgcraft_rules();    /* the same: merge, step rule, lay parts, whose bench it is laid on */
void t_t1554_bldglive_rules();   /* T-1554: the 5% / 1% steps, the kinds kept, the merge, the first write, the lay's halves */
void t_t1554_bldglive_wiring();   /* T-1554: the writer, the first write, the lay, the log family, protocol 183 */
void t_t1554_bldglive_bartake();   /* T-1554 review fold: the runner takes a town mine record's saved bar once at the lay; the age rule */
void t_t1554_return_lay();   /* T-1554 F2429: a link return lays no record of this game's own or older over its live buildings */
void t_t1569_join_rebase();   /* T-1569 D3 (F2423): the join clock jump re-bases the medical fed-check stamp; copies skipped */
void t_t1581_area_left_owed();   /* T-1581: the 'area left' clean-up only for an area that owes it - each keeping site marks its area */
void t_t1582_resend_marks_loaded();   /* T-1582 F2497: the resend of a held-back own save marks the loaded copy as loaded from the record it made */
void t_t1584_update_backup();   /* T-1584: the one-time backup before an update - taken / skipped, one attempt, space, lines, notes round trip, wiring */

void t_t1587_spot_gone_apply();   /* T-1587 (F2515 D): a spot item a gone entry newer than its area file names is removed (one clock, one item per entry); a later roll, another game's file and every other guard keep it */
void t_t1587_map_holder_requeue();   /* T-1587 (F2575): a map naming another holder after the re-arm queues the sector's catch-up again; one ask either order */
void t_t1587_own_base();   /* T-1587 (T3476): own work is measured beyond the newest record this game holds, not its first loaded copy */
void t_t1587_spot_gone_end();   /* T-1587: a row whose spot still holds the item takes the save's stamp; a released row ends only at the echo of a newer upload */
void t_t1587_scan_record_first();   /* T-1587: the zone / roster scan's row-less piece - a held record decides it, nothing sent */
void t_t1525_restore_wait();   /* T-1525: the restore's row-less piece waits for its area's records, as the zone scan does */
void t_t1525_review_folds();   /* T-1525 review folds: live read on the own-finished return, deferred reset held, sent takes all, help road stamped */
void t_t1525_own_note();   /* T-1525 (T3546): a mod-own note older than the row leaves it alone; LOW-1 single player; LOW-2 sent */
void t_t1587_own_record_wins();   /* T-1587 (owner 2074): this game's own record wins at load, ties included; the first look yields to it */
void t_t1587_own_finished_broken();   /* T-1587 (T3390): an own finished piece's record lays its broken flag; the first look follows the apply */
void t_t1587_rebuild_shared();   /* T-1587 LOW-3: an own rebuild under another placement's removal mark is shared, never removed */
void t_t1587_record_first();   /* T-1587 rule 13 (F2526): a restored piece with no row and a held record - the record decides, nothing sent */
void t_t1587_live_record_wins();   /* T-1587 rule 14: a held piece record's live values win over the save */
void t_t1587_record_rules_wiring();   /* T-1587 rules 13 / 14: the wiring in build.cpp / store.cpp */
void t_t1587_spot_gone_wiring();   /* T-1587: the wiring in items.cpp / store.cpp */
void t_t1587e_close_build();   /* T-1587 rule 12 (F2567 B): the area close drops made rows only with no other game; a listed made row is rebuilt unless a gone entry names it */
void t_t1587e_capped_write();   /* T-1587 rule 12 (F2567 defect 1): an area over the caps is written capped, made rows first */
void t_t1587e_wiring();   /* T-1587 rule 12: the wiring in items.cpp / store.cpp */
void t_t1587e_own_echo();   /* T-1587 (T3463): this game's echoed write is its kept record; an unload clears its ground generation */
void t_t1122_roller_rule();     /* T-1122 roller (owner 1577 c) */
void t_t1122_roller_wiring();
void t_t1122_roller_fold1();
void t_t23_review_fold();   /* T-23 review fold */
void t_t23_review_fold5();   /* T-23 review fold 5 */
void t_t23_help_fix();   /* T-23 fix (T1963) */
void t_t23_review_help_retire();   /* T-23 review fold: the retire's work from the saved help, kept on a failed completion, counted once */
void t_t858_end_paths();   /* T-858 fold (T1914): every end path sends END with the unrun list, also when the talker closed */
void t_t1222_claim_skip();   /* T-1222: the job set-up's claim of a world node is skipped, nothing else */
void t_t1222_gate_answers();   /* T-1222: a rock opens for anyone; machines under each base-access option as before */
void t_t1222_wiring();   /* T-1222: the row, the detour's skip, the three gates */
void t_t1222_left_open();   /* T-1222: a left click on a built rock the engine opened nothing for opens its window; nothing else does */
void t_t1222_left_wiring();   /* T-1222: the two rows, the select virtual's hook, the order in the detour, the install, the report */
void t_t1250_team_left_open();   /* T-1250: a left click on a built teammate's building opens its window; a move in it is no theft */
void t_t1250_team_left_wiring();   /* T-1250: the detour hands non-node buildings to TeamLeftOpen; its order; the report; rcgive lclick */
void t_t1222_steal_take();   /* T-1222: a rock's window against this player's own is no theft; every other pair keeps its answer */
void t_t1222_claimskip_lever();   /* T-1222 TEST-ONLY claimskip: the claim skip is bypassed only while the DEV switch is off */
void t_t1222_steal_wiring();   /* T-1222: the stealing decision's world-node rule before the kit table's early return, its counter */
void t_t1571_money_pair();   /* T-1571: this player's own window with a teammate's building or a rock is no trade; every other pair keeps the engine's answer */
void t_t1571_money_wiring();   /* T-1571: the two hooks, their install, the shop looked for again, the rows, the report, the caravan gate */
void t_t1571_box_sale();   /* T-1571: a sale straight out of a teammate's box or a rock pays this player's purse, its price the player's */
void t_t1672_bought_onto_stack();   /* test_main.cpp: units bought or put onto a stack already in a box another game writes keep their item and their buyer */
void t_t1672_put_give_done();   /* suite_part7.cpp: an accepted unpaired put tells the box's writer 'give done'; no other answer does */
void t_t1672_box_trade();   /* suite_part7.cpp: a player's box as one side of a shop trade: who pays, who is paid, what is refused first */
void t_t1191_beside_spot();
void t_t1191_bfac_text();
void t_t1077_copy_may_ask();   /* T-1077: the hover's filter on another game's NPC - the copy's greeting list is not a refusal */
void t_t1077_wiring();   /* T-1077: TcHover's copy filter, the NPC's game's full test, the preload and the show lever */
void t_t1468_player_no_talk();   /* T-1468: the hover / menu talk check answers no talk on another player's character, as the click */
void t_t1187_hold_end();   /* T-1187: the end waits for any held line (as TkHoldEndFor calls it); which held lines a lost answer or a run that did not happen lists as unrun */
void t_t1235_wander_line();   /* T-1235: the [SPAWN] wander line's distances, cap and wandering-call test, and its wiring in towngen.cpp */
void t_t1235_keepaway();   /* T-1235 (owner 1478 b): a new wandering group kept 1382.4 on the ground from every live player character and out of other players' bases; the stale snapshot refuses; its wiring */
void t_cursorpiece_y();   /* T-1343 / T-1388: `buildtest cursor` puts its test piece at the floor when a building stands at the character's height (0x9B1CD0), else the ground (buildnear::CursorPieceY) */
void t_cursorjoin_confirm();   /* T-1122 (effort cursorjoin): `buildtest cursor .. commit` runs the placement confirm 0x4DA6F0's own steps (town pick 0x4D6300, region add, group step) before the commit, and leaves the list's state 2 */
void t_t1408_chain();   /* T-1408: the TEST-ONLY `buildtest cursor <sid> chain <wall|last>` lever - its checks, the end read, the turn before the move, the rows */
void t_t1408_chainend();   /* T-1408 chain fold: the chain lever's free end and heading, both orientations; forward across the seam */
void t_t1408_fold8();   /* T-1408 fold 8 (F1291): one queue turn per wall group, winner first; owed steps decided with the group; help behind records; lowering work's own stamp */
void t_t1408_fold10();   /* T-1408 fold 10 (F1331, F1304, F1312): a member's change is its group's, progress kept in range, a grouped copy's ruin puts the group back, work past a rebuild, group lines' cap, siblings lowered by the hit's size, a waiting turn takes no slot, a short group not whole, a refused repair's job ended */
void t_t1408_fold14();   /* T-1408 fold 14 (F1429): a copy's help baseline follows the materials record it reads - grouped members' writes, a delivery counted once, join / leave */
void t_t1408_fold13();   /* T-1408 fold 13 (F1418 / F1419): wall groups shared from the owner - the group fact, the held engine join, the join order, the lead copy's progress */
void t_t1408_fold9();   /* T-1408 fold 9 (F1296): help behind a loading area list, an unfinished winner ended, a hit lowers the helper copies' group, owed steps per member area whatever the link, each record's retry gap in a group turn */
void t_t1408_fold7();   /* T-1408 fold 7 (F1283): the owner's load adopts a record's stamp (no step), newest first, ties by the higher share, owed steps */
void t_t1408_fold6();   /* T-1408: a wall group's progress carries one group step stamp in every record; the newest stamp wins at the owner's apply; holds end on real events */
void t_t1408_heldresend();   /* T-1408 fold 3: a re-send of parked (HELD) help work keeps the held state; the later apply sends released */
void t_t1408_wallhelp();   /* T-1408: help on a grouped wall copy - the order rows, the member share redraw, the owner's wall step wiring */
void t_t1240_cursor_commit();   /* T-1240: `buildtest cursor ... commit` - the commit word, the click's own refusal checks in its order (the engine's texts), the place-then-PlacementCommit wiring */
void t_t1187_wiring();   /* T-1187: TkHoldEndFor's decision, the unrun list and cap drop through TalkHoldMayListUnrun, the fold-2 note, the held run's [TALK] line */
void t_t1130_plainkind_lever();   /* T-1130 TEST-ONLY boxtest plainkind: the plan (shop, nobody's, no undos), the world server takes both kind changes, the arm's window */
void t_t1130_kind_label();   /* T-1130: a nobody's box carries its undos whatever its label (kind 1 with them); the restock hold per home; the set-up stock without the kind */
void t_t860_act_owed_table();   /* T-860 / T-859 (owner 1551 a): the owed table - newest per key, the new copy's binding, the cap */
void t_t860_act_owed_cases();   /* T-860 fold 1: two opposite acts, a refusal, a may-pass re-asked, a region reload, the roster */
void t_t860_act_owed_step();    /* T-860: settled / resent once / ended from the owner's STATEs, no clock */
void t_t860_act_owed_wiring();  /* T-860: the note, the judge, the binding, the clears, the counter and line in the sources */
void t_t1078_town_mismatch();   /* T-1078: the [BUILD] town mismatch decision, its link word, the session cap, once per piece per state; the line's sites in build.cpp */
void t_t36_piece_material();   /* T-36 (F1186): the [PIECECHECK] material verdict by each part's own set (own / +0x248 / default / unread); its wiring */
void t_t1429_statedump_v3();   /* T-1429 v3: the outline / 10-unit position forms and the lever v3 wiring */
void t_t1429_statedump_town_name();   /* T-1429 (F1302): a town's dump name drops the engine's per-launch number */
void t_t1429_statedump_format();   /* T-1429 step 2: the TEST-ONLY statedump lever's [DUMP] line format (escape, sort, #n repeats, totals) and its wiring */
void t_t578_seat_wire();     /* T-578: POSE kind 4 (a seat) on the STATE wire */
void t_t578_seat_decide();   /* T-578: the seat decisions - owner send, copy take / hold / full / unresolved, release */
void t_t578_seat_wiring();   /* T-578: the seat wiring - owner read, copy step and releases, engine calls, snap gate, protocol 250 */
void t_t1494_gametime();     /* T-1494: body limits in game units - m = 1 unchanged, m = 5 a 5x walk kept, m's window, the sender's scale */
void t_t1494_wiring();       /* T-1494 fold S3: replicate.cpp / store.cpp source text - the sender's game-time cap, the receiver's m sites, the clock */
void t_t1494_floor();        /* T-1494 attempt 2: the route-ask hold on the copy's own request, the sped-up send cadence, the delay's moving interval */
void t_t1494_pathgap();      /* T-1494 measure (owner 1958 b): the drift bar = the distance from the owner's recent path (PathStretchDist)
                                 - 0 on the stretch and ahead on it, behind = to the replay point, off = to the path, a held stop's leg */
void t_t1494_reach();        /* T-1494 attempt 3: the goal's reach in game time (GoalReachDist), the keep-walking point unchanged, the 5x pick */
void t_t1534_send_rule();    /* the send pass by frames or by the clock: 60 frames and above as by frames alone, slower ones 0.2 s / speed, a hitch, a pause, a load, the traffic */
void t_t1534_send_who();     /* who goes with which pass; a townsperson's reports and its speed memory are frame for frame those of the frame count alone */
void t_t1534_send_replay();  /* a copy's replay fed by a slow owner's reports never runs dry; by frames alone it does */
void t_t1534_send_wiring();  /* replicate.cpp's pass, the second report left out, the counter; the TEST-ONLY slowframes lever */
void t_t1462_editor_tool();   /* T-1462: the Level Editor window and the rebuild_navmesh block in a multiplayer world */
void t_t1505_rename_world();   /* T-1505: RENAME WORLD - its name check, world.txt line 1, the joined folder by id, its dialog and words */
void t_t1547_loading_holder_kept();   /* T-1547: a connected loading holder keeps its areas up to the limit; the waiting reports before the area check after a stall */
void t_t1557_live_rotate_norecord();   /* T-1557 (A) the own-record rotate keeps the live file present; (B) a no-record slave check names its branch */
void t_t1549_secfill();   /* T-1549 L3: itemtest fill - one section of an own character filled (DEV) */
void t_t1549_pbopen();   /* T-1549: packbuytest open - the trade window opened through the buy's road and left open (DEV) */
void t_t1557_capture_engine_squad();   /* T-1557: capturetest's slaver made by the engine's squad maker, its uid and key waited for; `kill uid:<n>` */
void t_t1429_cursor_answer();  /* T-1429: the build cursor's whole town answer `buildtest place` / `townpick place|hold` refuse with */
void t_t1552_person_cut_real();     /* suite_part8.cpp: a squad file cut into shell + persons and assembled back */
void t_t1552_person_fixed_form();   /* suite_part8.cpp: the same person gives the same bytes from any position or squad */
void t_t1552_person_refusals();     /* suite_part8.cpp: carried / shared member, waiting, doubled, bad shell */
void t_t1552_person_set_codec();    /* suite_part8.cpp: the record set's bytes */
void t_t1552_person_judges();       /* suite_part8.cpp: owner of a uid, orphan uids */
void t_t1552_person_trip();         /* suite_part8.cpp: the TEST-ONLY round trip (persontrip=1) */
void t_t1552_set_game_wiring();     /* suite_part8.cpp: the game's set wiring; the TEST-ONLY round trip switch gone */
void t_t1552_set_store();           /* suite_part8.cpp: the world server's stored shell, person files and what a game is sent */
void t_t1552_set_refused();         /* suite_part8.cpp: what the store refuses; a person's key */
void t_t1552_set_index();           /* suite_part8.cpp: the person index, rebuilt from the stored shells */
void t_t1552n_dumpdie_dev_only();   /* suite_part8.cpp: the TEST-ONLY dumpdie lever is DEV-build only, dump then end */
void t_ownsave_damage_lever();   /* suite_part8.cpp: the `ownsave damage` lever's key and byte flip */
void t_t1595_newer_squad_laid();   /* suite_part8.cpp: a squad record is laid whatever person stands twice; the one refusal */
void t_claim_wait_held_moves();   /* suite_part8.cpp: the load's claim wait (release event, bound, final) and a held squad's haul / medic take and drop */
void t_t1580t_older_save_server_wins();   /* suite_part8.cpp: T-1580 owner 2107 - the host's older save loads with the server's records winning; F2578 - a refused squad / unreadable money record is never written over */
void t_t1578z_old046_forms();       /* suite_part8.cpp: the DEV lever resurrect old046 - its form-4 row and died note equal 0.4.6's */
void t_t1568_refile_entry();        /* suite_part8.cpp: the filer's entry check - a piece with a map is emptied first, one without filed as before */
void t_t1568_refile_model();        /* suite_part8.cpp: a waiting-list model replaying a Partial then a Stitch result for one piece, and the reverse */
void t_t1568_refile_lines();        /* suite_part8.cpp: the check's line - one per piece id a minute, the held count */
void t_t1539_refile_switch();       /* suite_part8.cpp: the DEV test switch navtest refile - off notes and files as is, on empties first; DEV-build only */
void t_t1539_loaded_hold();         /* suite_part8.cpp: navtest stitchrace loaded - the forced Stitch queued only after the Partial-filed piece is loaded; the hold's steps and ends */
void t_t1568_refile_wiring();       /* suite_part8.cpp: the check sits in the filer's one detour; the navtest lever is DEV-build only */
void t_t1552_set_flags();           /* suite_part8.cpp: the RECORD flags bit 3 and the index line's field 18 */
void t_t1552_set_wiring();          /* suite_part8.cpp: the world server's set wiring */
void t_t1552_set_send();            /* suite_part8.cpp: a game's cut of a squad record into a set, laid back into the same squad */
void t_t1552o_host_set();           /* suite_part8.cpp: the host's copy of a stored set, built from the world server's pieces */
void t_t1552_set_send_whole();      /* suite_part8.cpp: a squad record that goes whole, per reason */
void t_t1552_set_lay_kept();        /* suite_part8.cpp: the persons a game keeps; 1 of 12 carried laid with the 11 kept */
void t_t1552_set_lay_waiting();     /* suite_part8.cpp: a missing person holds the lay until he arrives */
void t_t1552_set_lay_elsewhere();   /* suite_part8.cpp: a person alive in another squad is left out */
void t_t1552_set_cut_once();        /* suite_part8.cpp: the one-parse cut gives the member-by-member cut's bytes */
void t_t1552_set_owner();           /* suite_part8.cpp: a person another stored shell owns is not taken */
void t_t1552_set_drop();            /* suite_part8.cpp: a gone shell's persons no other shell lists */
void t_t1575_d_orphan();            /* suite_part8.cpp: T-1575 D-orphan - a person's file recycled only when reported gone; orphans kept, adopted, swept */
void t_t1575_d_orphan_fold();       /* suite_part8.cpp: T-1575 D-orphan review fold - listed persons in flight, the WIPE mark, the gate's cycle rule wired, the book flushed per pass */
void t_t1552_listed_other_line();   /* suite_part8.cpp: the [UIDKEEP] listed-under-another-uid line is wired; P360 gone */
void t_t1429_f2601_handle();   /* suite_part8.cpp: T-1429 (F2601) a listed person found by his save handle (recordbuild.h, uidkeep.h) */
void t_t1429_wholegone_decide();   /* suite_part8.cpp: T-1429 (F2616) a squad written whole tells the world server who left it - gate, kept reason, pick, send at the write's confirm, hand-over at a take-over, the server's orphan (personrec.h WholeGone*) */
void t_t1429_wholegone_wiring();   /* suite_part8.cpp: T-1429 (F2616) the whole road's wiring in store.cpp */
void t_t1659_first_wake_decide();   /* suite_part8.cpp: T-1659 - a squad this save never activated gets the record's people as saved: the read's answer, the mark cleared and put back (squadswap.h) */
void t_t1659_first_wake_wiring();   /* suite_part8.cpp: T-1659 - the member loader's hook and the one shared answer in store.cpp */
void t_t1669_watchpick_decide();   /* suite_part8.cpp: T-1669 - the watched character: a living one before a dead one, never one being destroyed; the held one let go once he is gone (watchpick.h) */
void t_t1669_watchpick_wiring();   /* suite_part8.cpp: T-1669 - its wiring in the destroy hook, the pick and the zone tick */
void t_t1669_dead_squad_ends();   /* suite_part8.cpp: T-1669 - the emptied dead-body squad's destroy ends its record: the mark reaches the decision */
void t_t1660_id_taken_again();   /* suite_part8.cpp: T-1660 - a copy squad refused its id takes it once the holder is removed */
void t_t1660_name_retry();   /* suite_part8.cpp: T-1660 - and when the holder goes after the last announcement */
void t_t1660_person_seated();   /* suite_part8.cpp: T-1660 - a returning person takes his seat in this game's own squad */
void t_t1660_load_real_person();   /* suite_part8.cpp: T-1660 - a handle alone is no person: the template, a lone person's name, and where the people really are */
void t_t1660_load_takes_id();   /* suite_part8.cpp: T-1660 - a saved squad whose people are all on the record of a squad that stands nowhere takes its id */
void t_t1660_load_file_found();   /* suite_part8.cpp: T-1660 - a saved squad's file is found in the save folder; a failed read names its step and decides nothing */
void t_t1660_first_record_waits();   /* suite_part8.cpp: T-1660 - no first record of a squad while somebody living in it has no number */
void t_t1661_first_record_template();   /* suite_part8.cpp: T-1661 - a caged prisoner in a new squad: a stored template that did not read keeps his first record waiting, another one ends it */
void t_t1661_take_for_ask();   /* suite_part8.cpp: T-1661 - the squad its writer let go is taken, not asked for; a refusal of that take ends */
void t_t1661_known_template();   /* suite_part8.cpp: T-1661 - a listed person whom the file stores no character of is known by the template noted before; never known, he gets no new number */
void t_t1660_load_same_people();   /* suite_part8.cpp: T-1660 - a saved copy is known by its people's handles before it is released */
void t_t1660_two_games();   /* suite_part8.cpp: T-1660 - two games loading one place: one squad gives way, the copy ends with the right id */
void t_titleleave_rules();    /* suite_part8.cpp: going back to the title - which reset is one, what is refused after it, the world server's fate */
void t_titleleave_wiring();   /* suite_part8.cpp: every writer, sender and press named there asks before it acts */
void t_t1429_restock_keeps_fresh();   /* suite_part8.cpp: T-1429 (owner decision 2128) a squad the game restocks keeps its fresh men: no record swap inside its own fill, the saved men on its gone list (squadrestock.h) */
void t_t1552_f2451_build_decide();   /* suite_part8.cpp: a build from a squad's record and its people living here (recordbuild.h) */
void t_t1552_f2452_delete_line();   /* suite_part8.cpp: the squad-delete caller / state line (F2452) */
void t_t1575_f2456_cut_waits();   /* suite_part8.cpp: T-1575 F2456 - a record is cut only once another record listing the person is stored (recordbuild.h) */
void t_t1575_f2495_slavekeys();   /* suite_part8.cpp: T-1575 F2495 - old owner keys match their full key (KeyMatch); the slave block format 3 keyed by index */
void t_t1552v_kept_lines();   /* suite_part8.cpp: T-1552v (F2589) - a man kept away keeps his whole line in the stored file's members' list, carried each write, gone with him */
void t_t1652_fields_cut();   /* suite_part8.cpp: a squad with a home town, slaves and stolen marks goes as a set and joins back; an unknown field goes whole */
void t_t1652_absent_slave();   /* suite_part8.cpp: a slave this game does not have keeps his entry */
void t_t1652_whole_replaced();   /* suite_part8.cpp: a set with few of the people over a stored whole file loses nobody; a person who changed squads */
void t_t1652_wiring();   /* suite_part8.cpp: its wiring in the world server and the game */
void t_t1552g_keep_away();   /* suite_part8.cpp: T-1552g (F2534) - listed people with no body here stay listed; the world server keeps them away, refusing nothing (T3405, a swap, a hire, a death, a whole write) */
void t_t1552g_keep_wiring();   /* suite_part8.cpp: T-1552g (F2534) - the wiring of the keep, the cut, the gate, the arrival, the whole index and SET_GONE */
void t_t1552g_recheck_fold();   /* suite_part8.cpp: T-1552g re-check fold (F2534) - SET_GONE's stored set written again at once, the told gone reasons sent again at a relink, a death only from its runner, a whole write's notes, the whole away marks read back */
void t_t1552g_recheck_wiring();   /* suite_part8.cpp: T-1552g re-check fold (F2534) - the wiring of the rewrite, the hold, the whole away book, the death gate and the relink resend */
void t_t1552h_kept_back_decide();   /* suite_part8.cpp: T-1552h (T3407) - which record a wake loads, which arrival is taken, when the stored set goes back to its writer */
void t_t1552h_kept_back_lay();   /* suite_part8.cpp: T-1552h - 3 carried + 9 kept lay into the whole 12-person file, nobody twice */
void t_t1552h_kept_back_wiring();   /* suite_part8.cpp: T-1552h - the send-back, the mark strip, the kept stamp and the load roads' one question */
void t_t1552h_kept_back_sequence();   /* suite_part8.cpp: T-1552h review fold - arrival then wake, the context case, the stamp used once */
void t_t1575_f2495_folds();   /* suite_part8.cpp: T-1575 F2495 review folds 1-6 and the real T3357 squad file (data: Dust_Bandits_65542.platoon) */
void t_t1575_f2495_lockkey();   /* suite_part8.cpp: T-1575 F2495 - the dialogue lock key carries the index (key book, list key part, CONTEXT); an old key keeps matching by rule 1 */
void t_t1575_f2495_twins();   /* suite_part8.cpp: T-1575 F2495 - a person in a squad file is keyed by serial, type and index: twins split and keep their own uids (uidkeep.h, personrec.h, ownrec.h) */
void t_t1575b_savefault_port();   /* suite_part8.cpp: the T-1573 port into the write queue - pick / defer / stop / label behaviour (hbmath.h) */
void t_t1552_f2451_wired();   /* suite_part8.cpp: the two F2451 checks, their lines and REPORT words are wired */
void t_t1586k_taken_remake();   /* suite_part8.cpp: T-1586 (F2573) - a person another game runs is never re-made here as a second body or a new uid (recordbuild.h TakenRemakeDecide, its wiring) */
void t_t1586l_listed_runner();   /* suite_part8.cpp: T-1586 (T3462) - the runner by the squad's own list gives a RUNS take over a keeper with no body; the writer grant clears a refused ask */
void t_t1586l_else_remake();   /* suite_part8.cpp: T-1586 (T3452) - a person put to sleep here and re-made in a new squad comes back under his uid from another squad's record; the 'nothing stored' answer clears the asked mark */
void t_t1587h_own_pickup_rows();   /* suite_part8.cpp: T-1587 (T3508) - a record row this game's own pickup took is not built back on a take-over; a part pickup leaves the rest */
void t_t1587g_away_areas();   /* suite_part8.cpp: T-1587 (F2577) - a cut-off game's areas count as open for the reconnect window where the question is whether any game still sees the items; the window's end marks the ground record closed */
void t_t1587i_spot_record();   /* suite_part8.cpp: the item spot record spots.<sx>.<sy> - id, bytes, refusals, the clock, the row cap */
void t_t1587i_spot_judge();   /* suite_part8.cpp: the world server's holder / generation + 1 rule and the writer's keep */
void t_t1587i_bench_folds();   /* suite_part7.cpp: the town bench review folds - one craft lay, the note's mark or gap, the retry a player's change drops, a finished order before its box */
void t_t1587i_spot_folds();
void t_t1671i_shelf_restored();   /* suite_part8.cpp: an item the area's file put back into a spot */
void t_t1671i_shelf_order();   /* suite_part8.cpp: the emptied row waits for its taker's record */
void t_t1587i_craft_road();   /* suite_part8.cpp: the craft road's review folds - a sent worker's step, the free / reuse boundary, the head product, a missing list record, the compare's pending count, live display */
void t_t1587i_craft_step_fault();   /* suite_part8.cpp: the craft step's own list read faulting waits as on a bench not cleared */
void t_t1587i_craft_lay_absent();   /* suite_part8.cpp: the craft work lay on a building with no craft work clears; a true fault stays and is said once a minute per bench */
void t_t1587i_craft_lay_idle();   /* suite_part8.cpp: the craft lay on an idle bench - an empty list's slot never laid or emptied; change-only writes and count; the emptied line */
void t_t1587i_craft_bar_roads();   /* suite_part8.cpp: the take-over, the kept lay and a record's apply write a crafting bench's bar only over an order, as a number, never while linked to the box */
void t_t1587i_craft_check_part();   /* suite_part8.cpp: F2586 - a box write's change check carries the bench's work and finish count */
void t_t1579_long_ids();   /* suite_part8.cpp: T-1579 - game-data ids up to 255 characters in every item format; the over-long id's release line */
void t_t1606_caravan_follow();   /* suite_part8.cpp: T-1606 - a caravan's trade window follows its packs in place (the pure decisions) */
void t_t1606_caravan_wiring();   /* suite_part8.cpp: T-1606 - the follow's call sites, counts and lines */
void t_t1604_dead_carrier();   /* suite_part8.cpp: T-1604 - a pack on a dead body: the owner search's order, the death list's copy-out, the walk's wiring */
void t_t1608_books_writer();   /* suite_part8.cpp: T-1608 - a teammate bench's Books asked of its writer now; the writer's test; one retry; the refusal reasons */
void t_t1608_books_gameline();   /* suite_part8.cpp: T-1608 (owner 2134) - a start whose Books cannot be had shows the game's own 'Not enough artifacts' message; the show / no-show mapping; the link switch; the wiring */
void t_t1609_moved_away();   /* suite_part8.cpp: T-1609 - a person moved to another squad under a new handle is not copied back into the old one (former members, the uid check) */
void t_t1587i_craft_check_fold();   /* suite_part8.cpp: T-1587 review fold L1 / L2 - the check's bench part on both roads; the stops once a second */
void t_t1610_cause_lines();   /* suite_part8.cpp: T-1610 - the cause lines' gate keys, when each is due, and where each is written */
void t_t1605_font_headers_rules();   /* suite_part8.cpp: T-1605 - where the header re-set after a font rebuild runs; which HeaderPlace children are re-set */
void t_t1605_font_headers_wiring();   /* suite_part8.cpp: T-1605 - the rebuild's detour runs the game's rebuild first, then re-sets only the mod's two tables' headers; installed beside the font guard; its report counters */
void t_t1616_cage_left_repair();   /* suite_part8.cpp: T-1616 - the cage a character leaves is read once; the empty-cage read skips only a cage its last occupant is in; a converted world's marker, its old mark and the one-time repair's choice */
void t_t1623_report_lines();   /* suite_part8.cpp: T-1623 - the six release log lines' words and fields, each gate's key, the due tests */
void t_t1623_report_wiring();   /* suite_part8.cpp: T-1623 - each line's call at its site, around the engine's calls, on its thread's road */
void t_t1633_report_lines();    /* suite_part8.cpp: T-1633 - the [STUCK] line's moments, kind, once-until-free decision, cap and words; the far SNAP holder tail */
void t_t1633_report_wiring();   /* suite_part8.cpp: T-1633 - each line's call at its site and its REPORT counter */
void t_t1633_food_reason();     /* suite_part8.cpp: T-1633 (b) - the [FOOD] line's reason, refinement, town's game, once per reason, bytes and words */
void t_t1633_food_wiring();     /* suite_part8.cpp: T-1633 (b) - the 'Getting food' hook: answer unchanged, player-only notes, main-thread drain, byte check, rows */
void t_t1556_look_change();   /* suite_part8.cpp: T-1556 - an owner's look changed after its first send: the print, the send decision, the editor close, the copy's re-attach; the wiring */
void t_fight_far_stale_step();   /* suite_part8.cpp: a fight-window copy far off with no fresh owner report - one line per stretch (windowbound.h FarStaleStep); the far lines' wiring */
void t_t1615_route();   /* suite_part7.cpp: T-1615 (owner 2131) - a teammate's dismantle and grouped wall build / repair go to the game writing the piece; the removal mark names the owner */
void t_t1615_wiring();   /* suite_part7.cpp: T-1615 - the dismantle click, the writer's drain, the removal write, the grouped-wall step / order / apply wiring */
void t_t1617_inv_dtor_wiring();   /* suite_part8.cpp: T-1617 - an inventory's destruction: the row, the per-thread depth in __finally, the stamp, the verdict, the booking and REPORT */
void t_t1561_gid_field();   /* suite_part8.cpp: T-1561 - a ground item's id in its own saved record: the field's text both ways, the save's and the load's choices, the rows carrying an id */
void t_t1561_gid_pick();   /* suite_part8.cpp: T-1561 - the record apply matches an item by the id it knows before any key; the key fallback for items with no id, counted */
void t_t1561_gid_wiring();   /* suite_part8.cpp: T-1561 - the required rows, the stamp and the read-back in the hooks, the drain, the id first on every road, the REPORT, probe P384 gone */
void t_t1618_shift_units();   /* suite_part8.cpp: T-1618 - a Shift buy asks for as many units as fit and are affordable (all, some, none, money, both, a plain click) */
void t_t1618_shift_wiring();   /* suite_part8.cpp: T-1618 - the Shift block's place in ShopSendTrade, the lowered amount in the request, the room line after the refusal */
void t_t1618_fold_units();   /* suite_part8.cpp: T-1618 review folds - the room less this buyer's unanswered units, what stopped a cut-down buy, the asks-for-one road not counted */
void t_t1618_hold_units();   /* suite_part8.cpp: T-1618 re-check - a buy behind an unanswered one held, a full queue refused, a held buy's turn */
void t_t1618_hold_wiring();   /* suite_part8.cpp: T-1618 re-check - the hold before a row is taken, the drain at the settle and a new click only, teardown, REPORT */
void t_t1627_placed_hold();   /* suite_part8.cpp: T-1627 - the plain delete of a squad whose people live on unnumbered in new squads is held; every earlier answer stays; the resolve */
void t_t1629_false_match();   /* suite_part8.cpp: T-1629 (F2634) - an old list entry matched by serial + type to another person's body (a reused serial) is refused by the stored template; the same person, an unread template and an index-carrying entry decide as before */
void t_t1629_false_match_wiring();   /* suite_part8.cpp: T-1629 - the other records' read, the decision, the set lay and the held delete ask the template; the REPORT count; no ids in the lines */
void t_t1629_held_list();   /* suite_part8.cpp: T-1629 (F2634) - the held list on disk: an old file reads as before (no template), the template line round-trips and an older reader skips it */
void t_t1627_placed_wiring();   /* suite_part8.cpp: T-1627 - the hold on both destroy roads, the resolves, the rebind drop, the list on disk, the slave entry fallback, the REPORT */
void t_t1605_font_headers_row();   /* suite_part8.cpp: T-1605 - the font rebuild's row in both tables and the signatures, optional:fontheaders, registered as a hooked row */
void t_steamfriends_not_listed();   /* suite_part8.cpp: T-1610 g - why a friend in a game is not listed; the fault lever's sample rows */
void t_t1587i_craft_box_marks();   /* suite_part8.cpp: a crafting bench's box marked for its write on an order list change and once per tenth of progress; the held box-write counters printed */
void t_t1587i_craft_lay_folds();   /* suite_part8.cpp: the craft lay's review folds - a refused lay empties, no head order on either side, the kept box key, the list record road, the queue cap */
void t_t1587i_craft_work();   /* suite_part8.cpp: a crafting bench's work (progress, input amounts) in its box's ledger - a crash and a hand-off between the box and the list write, the lay on a new runner */
void t_t1587i_craft_folds();   /* suite_part8.cpp: the craft count's review folds - the new runner's wait and compare, a read across a step's start, no copy of a held box, the slot on unload, the waiting copy's count */
void t_t1587i_craft_count();   /* suite_part8.cpp: the craft finish count - the box first, the list after; the crash points, a refused box write, a list edit, a hand-off */   /* suite_part8.cpp: the spot record's review folds - held row on an empty spot, teardown, later emptied time, retry, own gate */
void t_t1587i_spot_lay();   /* suite_part8.cpp: the kept refill time laid before the engine's step; the roll held until the area's records are in; the wiring */
void t_t1587h_gone_keep();   /* suite_part8.cpp: T-1587 (protocol 218) - a map item's gone row is kept until the item is seen again; the world server keeps the union and folds reported rows */
void t_t1586m_stored_id_away_grant();   /* suite_part8.cpp: T-1586 (T3464) - a copy squad is announced under its stored id; a writer grant that crossed this game's put-away of the squad is not kept (released where the put-away sent none) */

void t_t1533_putback_gone_line();   /* T-1533 F2443: the put-back after a 'gone' answer logs where the item went, unthrottled */
void t_t1533_boxback_drop_placed();   /* T-1533 F2446: the box-position drop says placed only when the item lies on the ground */
void t_t1533_handback_marks_box();   /* T-1533 F2449: a hand-back into a box marks its record */

/* A folder held in memory for coopwq::EarlierCarryAll, answering as the world folder does: names compared with case ignored, a
   locked file unreadable and immovable, a move refused onto a taken name. A .meta file holds an id (empty = no index line). */
struct EarlierSimFile { bool locked; bool isLine; std::string id; int version; long long len; unsigned int crc; };
struct EarlierSim : public coopwq::EarlierFolder
{
    std::map<std::string, EarlierSimFile> files;
    int said, movesMade, linesRead;
    std::string trace;   /* 'n' a stem's turn (Next), 'l' a line read, in order */
    std::string refuseFrom;   /* a move from this name is refused: a failure at run time, after the plan */
    EarlierSim() : said(0), movesMade(0), linesRead(0) {}
    static std::string K(const std::string& n)
    {
        std::string k = n;
        for (size_t i = 0; i < k.size(); ++i) if (k[i] >= 'A' && k[i] <= 'Z') k[i] = (char)(k[i] - 'A' + 'a');
        return k;
    }
    void Data(const std::string& n, long long len, unsigned int crc) { EarlierSimFile f = { false, false, std::string(), 0, len, crc }; files[K(n)] = f; }
    void Meta(const std::string& n, const std::string& id, long long len, unsigned int crc) { EarlierSimFile f = { false, true, id, 7, len, crc }; files[K(n)] = f; }
    void Lock(const std::string& n) { files[K(n)].locked = true; }
    bool There(const std::string& n) const { return files.find(K(n)) != files.end(); }
    std::string IdAt(const std::string& n) const
    { std::map<std::string, EarlierSimFile>::const_iterator it = files.find(K(n)); return it == files.end() ? std::string("<none>") : it->second.id; }
    long long LenAt(const std::string& n) const
    { std::map<std::string, EarlierSimFile>::const_iterator it = files.find(K(n)); return it == files.end() ? -1 : it->second.len; }
    std::vector<std::string> Names() const
    {
        std::vector<std::string> v;
        for (std::map<std::string, EarlierSimFile>::const_iterator it = files.begin(); it != files.end(); ++it) v.push_back(it->first);
        return v;
    }
    bool Has(const std::string& n) { return There(n); }
    bool Matches(const std::string& n, long long len, unsigned int crc)
    {
        std::map<std::string, EarlierSimFile>::const_iterator it = files.find(K(n));
        return it != files.end() && !it->second.locked && !it->second.isLine && it->second.len == len && it->second.crc == crc;
    }
    coopwq::EarlierLineFacts Line(const std::string& n)
    {
        coopwq::EarlierLineFacts l;
        ++linesRead; trace += 'l';
        std::map<std::string, EarlierSimFile>::const_iterator it = files.find(K(n));
        if (it == files.end()) return l;
        if (it->second.locked) { l.state = coopwq::kEarlierFileUnreadable; return l; }
        l.state = coopwq::kEarlierFileReadable;
        if (it->second.isLine && !it->second.id.empty())
        { l.parsed = true; l.id = it->second.id; l.version = it->second.version; l.len = it->second.len; l.crc = it->second.crc; }
        return l;
    }
    bool Move(const std::string& from, const std::string& to, std::string* why)
    {
        std::map<std::string, EarlierSimFile>::iterator it = files.find(K(from));
        if (it == files.end() || it->second.locked || There(to) || K(from) == refuseFrom) { *why = "refused"; return false; }
        const EarlierSimFile f = it->second;
        files.erase(it);
        files[K(to)] = f;
        ++movesMade;
        return true;
    }
    void Said(const std::string&, const coopwq::EarlierStep&, bool, const std::string&) { ++said; }
    void Next() { trace += 'n'; }
};

void t_t1558a_smith_folds();   /* suite_part8.cpp: T-1558 review folds - a bench waits for its smith's character and is set when it comes here; the runner's empty hand carries the stored smith; the empty hand's and the write's numbers */
void t_t1558a_craft_read();    /* suite_part8.cpp: T-1558 TEST-ONLY jobtest craftread / craftmade - argument shapes, the panel's predicted result and chance line, dev-build wiring */
void t_t1559a_light_ask();     /* suite_part8.cpp: T-1559 - the skill's light asked every frame for the runner's granted copies at a crafting bench and every other game's recorded smith; wiring and REPORT */
void t_t1559a_craft_light();   /* suite_part8.cpp: T-1559 TEST-ONLY jobtest craftread light words - light level, fresh-light byte, armour darkness factor, raw skill, wiring */
void t_t1459a_takeover_cycles();   /* suite_part7.cpp: T-1459 fold 1 - two away-and-back cycles: the take-over write is due again over this game's own hand-off */
void t_t1459a_handoff();   /* suite_part7.cpp: T-1459 (protocol 224) - the hand-off write: the mark from the writer answer's turn, the drain's pass, the world server's rule, the fuel / charge gate, the wiring */
void t_t1558a_craft_smith();   /* suite_part8.cpp: T-1558 (protocol 222) - a crafting bench's smith in its craft part: with and without one, an old record (no change), what each game does */
void t_t1572_link_mtu();   /* suite_part8.cpp: T-1572 (F2427) - every ENet host at the link MTU of 1200, ENet keeps the smaller end's, the link-up lines say it */
void t_t1619_open_select_wiring();   /* suite_part8.cpp: T-1619 TEST-ONLY cursortest open <boxKey> select - the left click's window call (PolicyNodeWindowOpen), the open-window refusal, the flag 9 read */
void t_t965_sale_record();   /* suite_part8.cpp: T-965 (decisions 2132 / 2174 / 2175) - an away owner's counter's sale total in its box record */
void t_t965_sale_book();   /* suite_part8.cpp: T-965 - the total booked into money.txt once, whatever is repeated, skipped or restarted */
void t_t965_sale_owed();   /* suite_part8.cpp: T-965 - an owner in the world but away; totals that end while money.txt cannot be written; records not readable */
void t_t965_sale_held();   /* suite_part8.cpp: T-965 - who makes the sale; a held sale is decided by the record's answer */
void t_t965_sale_wiring();   /* suite_part8.cpp: T-965 - the call sites in the world server and the game */
void t_t1636_bare_key_never_takes_id_name();   /* suite_part8.cpp: T-1636 (F2637) - a name with no id never takes an item named with an id by its text (gone-only and compare removals); a bare-key TAKE and a bound old name still find theirs */
void t_t1636_gone_row_roads();   /* suite_part8.cpp: T-1636 (F2637) - a removal applied from the holder's message writes no gone row, a real pickup does; the wiring */
void t_t1636_twin_lever();   /* suite_part8.cpp: T-1636 TEST-ONLY groundtest unhookedtwin - the twin's spot gives the shared item's very key; the staged compare removes the twin by key; when the compare may be asked again; the wiring */
void t_t1632_way_out_verdict();   /* suite_part8.cpp: trapped or not over the outer points: free at the first, three with no way, two, a busy one, off the map with and without a near floor */
void t_t1632_way_out_points();   /* suite_part8.cpp: the outer points, the candidates' list nearest first, the areas within reach, the lever's label */
void t_t1632_way_out_faces();   /* suite_part8.cpp: the map's own faces from a made piece: turned corners, replaced and added rows, neighbours of another piece; the middle, room and size of a face; which face is a candidate */
void t_t1632_way_out_spot();   /* suite_part8.cpp: the spot on made maps: a ledge, a sliver, an island, a closed ring, one with a shut and one with an open door, two pieces joined at the border, the wide reach, 'none' against 'unsure' */
void t_t1632_way_out_search();   /* suite_part8.cpp: the search over many frames on a made map: from start to end, dropped in each phase for each reason with nothing left, a held map, no map */
void t_t1632_way_out_again();   /* suite_part8.cpp: a map that changes starts the search again; the second reading; the character moved; the 800 cut-off; the shelf and open land; no spot */
void t_t1632_way_out_changes();   /* suite_part8.cpp: a map that becomes another at each question in turn, one that never rests, the three reads of a map at rest in order */
void t_t1704_locked_in();   /* suite_part8.cpp: a visitor behind a stranger's locked doors: a house, a yard, both, the upper floor, the doorway, a gate that stands open, a hole, unlocked in the pause, outside */
void t_t1704_locked_in_wiring();   /* suite_part8.cpp: the doors judged by the open's own question, asked again at the safe point, the state before the search */
void t_t1704_ringgeom();   /* suite_part8.cpp: the TEST-ONLY ring levers: the pieces close, the centres asked, the pulled preview, none of it in a players' build */
void t_t1632_unstuck_lines();   /* suite_part8.cpp: /unstuck: the approved lines word for word, which wins when two fit, what a finished search says, the last look before the move */
void t_t1632_waytest_wiring();   /* suite_part8.cpp: TEST-ONLY waytest: dispatched in the test build only; the search stepped every frame; go moves after the block, only when ready; the four map calls' rows in both tables and bound */
void t_t1628_owed_ends_by_the_owners_answer();   /* suite_part8.cpp: hits owed to an absent wall owner: summed from the writer's own copy, never from the owner's reported health; ended by its answer; a carried or repaired part not taken again */
void t_t1628_refused_at_the_return();   /* suite_part8.cpp: a hit on the owner's wall runs during its hand-back; a refused result stays owed and is asked again */
void t_t1628_answer_lost();   /* suite_part8.cpp: a resend is answered, not applied; a hit joined after a lost answer counts once */
void t_t1628_wall_ends_while_owed();   /* suite_part8.cpp: the attack brings the wall down; a wall gone, built again or unfinished ends the debt */
void t_t1628_two_writers_in_turn();   /* suite_part8.cpp: two writers' debts add up in any order over any loaded area copy; joined walls owe as one */
void t_t1628_wiring();   /* suite_part8.cpp: build.cpp asks the tested decisions; no STATE settles a debt */
void t_t1628_ruined_section_stays_down();   /* suite_part8.cpp: a hit on a joined section leaves its ruined neighbour's record alone */
void t_t1628_record_carries_the_hits();   /* suite_part8.cpp: the writer quit first: the lower record is taken; an owed hit after it is gated; no older, own or 0.00 record is taken */
void t_t1628_not_found_or_gone();   /* suite_part8.cpp: an ask not found yet waits; a debt on a wall its owner does not have ends */
void t_t1628_repair_reaches_the_lead_copy();   /* suite_part8.cpp: hits, the owner's whole or partial repair, a second absence with one hit: only that hit remains */
void t_t1628_kept_hit_writer_left();   /* suite_part8.cpp: a kept hit whose writer's game left is parked again */
void t_t1628_kept_hit_repaired();   /* suite_part8.cpp: a kept hit ends when its wall was repaired meanwhile */
void t_t1628_kept_hit_placed_anew();   /* suite_part8.cpp: a kept hit ends when its wall was placed anew */

void t_t1495_house_rules();   /* suite_part8.cpp: T-1495 - the engine's answer about a piece's house, the row's rule, the heal, the choice before a copy is made */
void t_t1495_house_loose_body();   /* suite_part8.cpp: T-1495 - a loose body never takes a house out of a record: the rule and the whole sequence */
void t_t1495_house_place();   /* suite_part8.cpp: T-1495 - world place -> place in a turned house -> world place */
void t_t1643_grow_list();       /* suite_part8.cpp: T-1643 - a list as long as what it holds (growlist.h) */
void t_t1643_area_look();       /* T-1643 - which loaded areas can hold a key's piece, an area's rows, the list's sum (arealook.h) */
void t_t1643_power_round();     /* T-1643 - 5,000 and 10,000 power pieces looked at in time at 60 and 10 frames a second */
void t_t1643_hitch();           /* T-1643 - a frame of 5 s has its looks spread over the frames after it */
void t_t1643_key_books();       /* T-1643 - 10,000 pieces, boxes among them: no owner forgotten, an area's rows are its own */
void t_t1643_power_rules();     /* T-1643 - the piece that needs no row, how long an answer stands, a player's fresh switch */
void t_t1643_wiring();          /* T-1643 - the plugin uses them: no fixed limits, the skipped walk, the rows' life */
void t_t1495_house_wiring();   /* suite_part8.cpp: T-1495 - the wiring in build.cpp and items.cpp */
void t_joinedclean_mark();   /* suite_part8.cpp: the play mark's file, what is on its way, what the next session carries on */
void t_joinedclean_names();   /* suite_part8.cpp: the copies' folder names, the file kinds, the files beside a copy */
void t_joinedclean_verdict();   /* suite_part8.cpp: age, future, no mark, unsent, open, run here, unknown file, link */
void t_joinedclean_half_states();   /* suite_part8.cpp: the empty table, what a join reads, which of two folders it picks; the order in store.cpp */
void t_joinedclean_seen();   /* suite_part8.cpp: the first-seen mark, and that it never stands in for a play mark */
void t_joinedclean_disk();   /* suite_part8.cpp: the file steps on a real folder of its own: rename, empty table, stop halfway, the rest */
void t_joinedclean_call();   /* suite_part8.cpp: the title screen's pump calls the clean-up */
void t_t1471_record_judge();   /* suite_part5.cpp */
void t_t1471_pending_judge();   /* suite_part5.cpp */
void t_t1471_lookalike();   /* suite_part5.cpp */
void t_t1471_namesakes();   /* suite_part5.cpp */
void t_t1471_named_undo();   /* suite_part5.cpp */
void t_t1471_refused_rebuild();   /* suite_part5.cpp */
void t_t1471_wiring();   /* suite_part5.cpp */
void t_t1526_fight_word_order();   /* suite_part8.cpp: the change number, the owner and a hand-over */
void t_t1526_fight_decide();   /* suite_part8.cpp: what a copy does about its owner's word, every combination */
void t_t1526_fight_wiring();   /* suite_part8.cpp: its wiring */
void t_t1664_house_search();   /* suite_part8.cpp: a house's inside list with entries that point to nothing */
void t_t1664_kept_holds();     /* suite_part8.cpp: what still holds a piece after such a search */
void t_t1664_house_wiring();   /* suite_part8.cpp: its wiring */
void t_t1691_made_outside();   /* suite_part8.cpp: furniture made by the mod in a ruin is made as the player's own placing makes it */
void t_t1664_near_piece();     /* suite_part8.cpp: a row's piece under a drifted key */
void t_t1640_turret_names();   /* suite_part8.cpp: a turret a load set lower keeps one name */
void t_t1640_turret_wiring();  /* suite_part8.cpp: its wiring */
void t_t1588_ranged_aim_wire();   /* suite_part8.cpp: whom a shooter aims at, at the end of STATE */
void t_t1588_ranged_show();       /* suite_part8.cpp: when it is said, stored on the copy and taken away */
void t_t1588_ranged_wiring();     /* suite_part8.cpp: the roads it takes */
void t_t1588_ranged_mark();       /* suite_part8.cpp: when the copy marks whom it aims at as its enemy */
void t_t1670_holder_records();   /* suite_part8.cpp: the person holder table - his copy in a squad record, and the save's copy at a load */
void t_t1670_holder_dismissed();   /* suite_part8.cpp: the person holder table - every point a program can end at while a person is dismissed */
void t_t1670_holder_given();   /* suite_part8.cpp: the person holder table - the same while he is given to another player */
void t_t1670_holder_rehired();   /* suite_part8.cpp: the person holder table - hired again, by the same player or another; people with no row */
void t_t1670_holder_table_and_wire();   /* suite_part8.cpp: the person holder table - the table's file and cap, the record field, the messages */
void t_t1670_holder_late();   /* suite_part8.cpp: the person holder table - late records, a second load on one link, a receiver who left, deaths, a claiming squad that does not load */
void t_t1670_holder_run();   /* suite_part8.cpp: the person holder table - the decisions of a written record, a hire, a set record's list and a delete that waits, run */
void t_t1670_holder_again();   /* suite_part8.cpp: the person holder table - a hire nobody heard of, a person back with his holder, a waiting delete, a refused squad's people */
void t_t1670_holder_wiring();   /* suite_part8.cpp: the person holder table - the roads it takes */
void t_t1464_step_clock();        /* suite_part8.cpp: a step on a fixed grid of the clock */
void t_t1464_round_steady();      /* suite_part8.cpp: every character once in 5 s at every frame rate */
void t_t1464_round_stall();       /* suite_part8.cpp: after a stall, no burst and the longest overdue first */
void t_t1464_round_set_changes(); /* suite_part8.cpp: characters coming and going in mid-round */
void t_t1464_round_measure();     /* suite_part8.cpp: the measured time between two updates */
void t_t1464_round_wiring();      /* suite_part8.cpp: its wiring */
void t_t1464_wake_clock_bound();  /* suite_part8.cpp: a knock-out longer than an hour reaches the copy */
void t_t1663_owed_home_area();      /* suite_part8.cpp: an owed home building at its area's load */
void t_t1663_taken_over();          /* suite_part8.cpp: a copy owed its home when this game takes it over */
void t_t1663_owed_home_wiring();    /* suite_part8.cpp: its wiring */
void t_t1679b_set_one_pass();   /* suite_part8.cpp: a squad's stored set put together in one pass, byte for byte as person by person */
void t_t1679b_adder_as_one_by_one();   /* suite_part8.cpp: people added one after another: the same answers and files */
void t_t1679b_set_reads_once();   /* suite_part8.cpp: how often the squad's file is read at 100 people */
void t_t1679b_dead_body_by_handle();   /* suite_part8.cpp: which line of the list a corpse with no uid is */
void t_t1679b_dead_body_gone();   /* suite_part8.cpp: which removal of a character takes him off his squad's list */
void t_t1679b_wiring();   /* suite_part8.cpp: the roads it takes */
void t_t1679b_lay_in_steps();   /* suite_part8.cpp: a set laid a step at a time gives the bytes of the lay at once */
void t_t1679b_waiting_sets();   /* suite_part8.cpp: the sets that wait to be laid: the newest bytes, a dropped set, the stamps */
void t_t1679b_kept_in_memory();   /* suite_part8.cpp: the kept persons in memory: a read after a write */
void t_t1679b_shell_reads();   /* suite_part8.cpp: what is read of a waiting set without laying it */
void t_t1679b_arrival_reads_no_file();   /* suite_part8.cpp: a set arriving for a squad built here from its record lays nothing in that frame */
void t_t1679b_refusal_puts_back();   /* suite_part8.cpp: a set that cannot be laid: the record before it comes back whole */
void t_t1679b_failed_write_again();   /* suite_part8.cpp: a file the writer could not write is kept, counted and tried again */
void t_t1679b_files_behind();
void t_t1679b_files_ahead();
void t_t1679b_kept_read_ahead();
void t_t1679b_slow_tick_line();
void t_t1679b_no_file_in_a_frame();
void t_t1679b_people_first();
void t_t1679b_unread_person_holds();
void t_t1679b_woke_behind();   /* suite_part8.cpp: a squad that woke with older people never takes its newest set's place */
void t_t1679b_waiting_squad_holds_home();   /* suite_part8.cpp: a camp is not filled again while its squad waits to be built */
void t_t1679b_owner_in_waiting_set();   /* suite_part8.cpp: a slave's owner looked for in a squad whose set waits */
void t_t1679b_later_wiring();   /* suite_part8.cpp: who has a waiting set laid and who drops it */
void t_t1679b_people_index();   /* suite_part8.cpp: who lists a person, asked through the index, equals asking every list */
void t_t1679b_take_over_calls();   /* suite_part8.cpp: how many files 100 squads that change hands ask about in a folder of 1000 */
void t_t1679b_people_index_wiring();   /* suite_part8.cpp: every question about people goes through the index, built at the load */
void t_t1679b_slow_tick_costs();   /* suite_part8.cpp: the file calls and waits of a slow store tick */
void t_t1679b_copy_settings_spread();   /* suite_part8.cpp: the owed settings of a take-over, a few at each look */
void t_t1679b_loaded_wait();   /* suite_part8.cpp: a squad refused in a loaded area is built once this game holds it */
void t_t1674_bag_first();           /* suite_part8.cpp: a pickup's mark waits for the bag */
void t_t1674_units_off_holders();   /* suite_part8.cpp: units taken off a pile, whoever holds the area next */
void t_t1674_full_gone_list();      /* suite_part8.cpp: a write of a long list with pickups that wait compares a few names only */
void t_t1674_near_player();        /* suite_part8.cpp: a pickup whose game dies while another player stands there */
void t_t1674_bag_first_wiring();    /* suite_part8.cpp: its wiring */
void t_t1679_gone_lists_same();   /* suite_part8.cpp: the gone lists looked up: the rows, order and counts of the row-by-row forms */
void t_t1679_apply_plan_same();   /* suite_part8.cpp: the plan of an apply, the same */
void t_t1679_gone_lists_limit();   /* suite_part8.cpp: a full list costs a few comparisons a name */
void t_t1679_sliding_item();   /* suite_part8.cpp: an item that slides keeps its name */
void t_t1679_reused_address();   /* suite_part8.cpp: an address given to another item */
void t_t1679_border();   /* suite_part8.cpp: an item over an area's border, on both games */
void t_t1679_one_id();   /* suite_part8.cpp: a take-over with a copy that rolled away, one id in two records */
void t_t1679_old_record();   /* suite_part8.cpp: another area's old record lists the item */
void t_t1679_map_item_back();   /* suite_part8.cpp: a map item comes back over a border under another holder */
void t_t1679_add_in_pick();   /* suite_part8.cpp: an ADD during this game's own pick-up */
void t_t1679_bouncing();   /* suite_part8.cpp: back and forth over a border */
void t_t1679_late_arrival();   /* suite_part8.cpp: an ADD says where a moved item lies now */
void t_t1679_refused_move();   /* suite_part8.cpp: a told place that could not be taken at once */
void t_t1679_wiring();   /* suite_part8.cpp: their wiring */
void t_t1642_one_found();   /* suite_part8.cpp: eight towns of one record, one found: written, laid back, joined again */
void t_t1642_old_record();   /* suite_part8.cpp: a record without places */
void t_t1642_version();   /* suite_part8.cpp: a town that changed to another version */
void t_t1642_one_place();   /* suite_part8.cpp: a mod's two towns of one record on one spot; a town with no place; player towns */
void t_t1642_moved();   /* suite_part8.cpp: a place that did not read, or a town a metre away */
void t_t1642_far();   /* suite_part8.cpp: a town removed and another of its name added far away; the 500-unit edge */
void t_t1642_kept();   /* suite_part8.cpp: a town that is not in this game keeps its row */
void t_t1642_other_save();   /* suite_part8.cpp: a save that is not of the record */
void t_t1560_two_towns();   /* suite_part8.cpp: one town wiped out, one of the same name emptied by a fault */
void t_t1560_old_table();   /* suite_part8.cpp: an older version's rows by name alone */
void t_t1560_messages();   /* suite_part8.cpp: the placed town in each message, both ways */
void t_t1560_server_restart();   /* suite_part8.cpp: the world server restarts in the middle of a refill */
void t_t1560_group_town();   /* suite_part8.cpp: which town of its name a group's home is */
void t_t1560_take_over();   /* suite_part8.cpp: a town wiped out after its squads were taken over */
void t_t1560_moved_town();   /* suite_part8.cpp: a loss at a place no town has any more */
void t_t1560_owed_rows();   /* suite_part8.cpp: another town's owed rows */
void t_t1560_version_name();   /* suite_part8.cpp: an unsure loss outlives the version the town showed */
void t_t1560_copy_town();   /* suite_part8.cpp: which town of its name a copy is given */
void t_t1560_wiring();   /* suite_part8.cpp: where the place is read and used */
void t_t1597_launch_spot();         /* suite_part8.cpp: where a copy's bolt may leave from */
void t_t1597_bolt_names();          /* suite_part8.cpp: a copy's bolt hurts only the player's character that bolt was fired at */
void t_t1597_one_game_decides();    /* suite_part8.cpp: every pair of shooter and victim, one wound at most */
void t_t1597_shooter_gone();        /* suite_part8.cpp: a bolt whose shooter is gone stays that copy's; a used handle or object is nobody's */
void t_t1597_passed_on();           /* suite_part8.cpp: shooter and victim change games while the bolt flies: one wound */
void t_t1597_hit_message();         /* suite_part8.cpp: the hit of a shooter who passed on since his fire is taken from his old game */
void t_t1597_wiring();              /* suite_part8.cpp: its wiring */
void t_t1683_shot_wire();   /* suite_part8.cpp: a turret's fire on the wire, and the older form */
void t_t1683_ready();   /* suite_part8.cpp: what a turret's fire waits for, and what it never waits for */
void t_t1683_launch();   /* suite_part8.cpp: the launch spot is checked against the turret */
void t_t1683_turn();   /* suite_part8.cpp: the barrel's turn, worked out by hand */
void t_t1683_look();   /* suite_part8.cpp: how often a missing turret is looked for */
void t_t1683_wiring();   /* suite_part8.cpp: its wiring */
void t_t1687_one_wound();   /* suite_part8.cpp: a shot at another game's player character wounds the one its game says, once */
void t_t1687_which();   /* suite_part8.cpp: which shots are decided so, and every other as it was */
void t_t1687_known_shots();   /* suite_part8.cpp: a decided hit is taken once for each shot known here */
void t_t1687_wire();   /* suite_part8.cpp: the shooter's game's word on MSG_SHOT_FIRED */
void t_t1687_wiring();   /* suite_part8.cpp: its wiring */
void t_t1326_owner_name();          /* suite_part8.cpp: a slave's owner named - a squad by its leader */
void t_t1326_caged_two_games();     /* suite_part8.cpp: a caging, the message, a rejoin and a take-over on two model games */
void t_t1326_wiring();              /* suite_part8.cpp: every reader uses the one name */
void t_t1326_cage_keeps();          /* suite_part8.cpp: a caged slave is not moved, stays a slave, and goes free when his owner is gone */
void t_t1675_unread_retry();        /* suite_part8.cpp: when a box that could not be read is read again */
void t_t1675_unread_turn();         /* suite_part8.cpp: the turns of the boxes that wait after their quick tries */
void t_t1675_unread_look();         /* suite_part8.cpp: the writer's look at a box that cannot be read */
void t_t1675_stale_again();         /* suite_part8.cpp: a record held out of date is written again */
void t_t1675_unread_leave();        /* suite_part8.cpp: an unread chest as its area leaves or the game quits */
void t_t1675_player_chest();        /* suite_part8.cpp: a player's chest under a notice is left alone */
void t_t1675_unread_asker();        /* suite_part8.cpp: the asking game's owed box, the line's cap, the names */
void t_t1675_unread_wiring();       /* suite_part8.cpp: its wiring */
void t_t1657_lair_ask_due();        /* suite_part8.cpp: probe P385 - when a camp's request for a squad is written */
void t_t1657_lair_ask_text();       /* suite_part8.cpp: probe P385 - the target in whole people and the lines */
void t_t1657_squad_hold_rule();     /* suite_part8.cpp: which squads this game answers "intact" for */
void t_t1657_squad_hold_table();    /* suite_part8.cpp: a row never answers for another squad */
void t_t1657_squad_hold_wiring();   /* suite_part8.cpp: where a squad goes in and out, and what the off-thread hook may do */
void t_t1319_leader_of_squad();     /* suite_part2.cpp: a hand-over names only a leader of the world squad handed over */
void t_t1657_copy_home_lay();       /* suite_part8.cpp: a copy with no home town is laid its record's, once, by the create road's rules */
void t_t1657_copy_home_wiring();    /* suite_part8.cpp: where the copy's home town is laid, and after what */
void t_t1681_words();               /* suite_part8.cpp: an admin's 'Delete building' - the words */
void t_t1681_record_flag();         /* suite_part8.cpp: the town building record's 'removed' flag */
void t_t1681_messages();            /* suite_part8.cpp: the request, the order, the admin check, the replies */
void t_t1681_target();              /* suite_part8.cpp: the game that does it, the deletable rule, the judgement, the ray */
void t_t1681_wiring();              /* suite_part8.cpp: where each step is taken */
void t_t1681_flag_rule();           /* suite_part8.cpp: the world server's rule for the 'removed' flag */
void t_t1681_people();              /* suite_part8.cpp: people inside, an order too old, the open job of a building */
void t_t1658_door_outage();        /* suite_part8.cpp: a door changed with no link to the world server keeps its change on every game */
void t_t1658_delete_final();        /* suite_part8.cpp: a deleted town building is gone on every game or on none */
void t_t1681_click_part();          /* suite_part8.cpp: a click on a building's door means the building */
void t_t1681_told_when_stored();    /* suite_part8.cpp: the admin is told 'deleted' when the write that ends the deletion has landed */
void t_t1681_open_purchase();       /* suite_part8.cpp: an open buy window does not sell a building that waits for its removal */
void t_t1681_lost_link();           /* suite_part8.cpp: a deletion pending, a write lost, or both, when the link goes */
void t_t1511_two_towns_one_id();   /* suite_part8.cpp: two towns of one id told apart by place; the town of an old record without it */
void t_t1511_changed_and_missing();   /* suite_part8.cpp: a changed version keeps its name; a missing town is never another one */
void t_t1511_both_forms_read();   /* suite_part8.cpp: a record with and without the place reads back; a broken name is refused */
void t_t1511_no_rewrite_loop();   /* suite_part8.cpp: the place is put on an old record once; 'Nowhere' never goes over a known town */
void t_t1511_own_piece_moves();   /* suite_part8.cpp: whose step moves a piece into its world town, and where a copy is made without it */
void t_t1511_save_nowhere();   /* suite_part8.cpp: a save's 'Nowhere' against a record's village is no lost work */
void t_t1511_wiring();   /* suite_part8.cpp: where build.cpp asks those rules */
void t_t1677_bench_unread();        /* suite_part8.cpp: a crafting bench whose work cannot be read: its items are saved at once */
void t_t1677_next_writer();         /* suite_part8.cpp: a player's box held out of date is not written over by the older contents it holds */
void t_t1677_bench_step();          /* suite_part8.cpp: a craft step that begins across the read sends no notice */
void t_t1677_bench_old_copy();      /* suite_part8.cpp: a copy older than the record is never written when the world ends */
void t_t1677_bench_wiring();        /* suite_part8.cpp: its wiring */
void t_t1678_from_save_person();    /* suite_part8.cpp: a person put back from the save goes by the save's mark, known by his full id */
void t_t1302_name_rule();           /* suite_part3.cpp: which words of an admin's line are the name (admintool.h ParseName) */
void t_t1302_name_commands();       /* suite_part3.cpp: a name with spaces on each command */
void t_t1302_name_refusals();       /* suite_part3.cpp: the lines that are still refused */
void t_t1658_lost_building();   /* suite_part8.cpp: a town building's write unanswered when its link went: sent again by the holder, given up to another game's record, kept while no holder is known */
void t_t1658_lost_cage();   /* suite_part8.cpp: the same for a cage's lock - this game's change and a teammate's request */
void t_t1658_lost_camp();   /* suite_part8.cpp: the same for an area's camp pieces record */
void t_t1658_lost_shop();   /* suite_part8.cpp: the same for a shop: a purchase, a sale and a refill, never counted twice */
void t_t1658_onstop_kinds();   /* suite_part8.cpp: TEST-ONLY dooronstop: a wall, a cage, camp pieces and a shop beside the doors */
void t_t1658_relink_squad();   /* suite_part8.cpp: a squad's write unanswered when its link went: sent again on the listed version, found stored, or given up */
void t_t1658_relink_gone();   /* suite_part8.cpp: the people such a write named as gone: kept till its answer, put back when it was not stored */
void t_t1658_relink_delete();   /* suite_part8.cpp: a squad's delete its link lost: sent again on the listed version, given up when another game has the squad */
void t_t1658_relink_wiring();   /* suite_part8.cpp: store.cpp asks both at the link-up */
void t_t1658_relink_kinds();   /* suite_part8.cpp: the removal of a box, door or town building record its link lost: owed again, never against a later record */
void t_t1658_piece_took();   /* suite_part8.cpp: a piece this player took down in a failing link is not made again from its record */
void t_t1658_relink_compare();   /* suite_part8.cpp: on a new link an area is compared with its holder once a fresh area map is here; the holder's pickup in a failing link is noted */
void t_t1594_part_order();   /* suite_part8.cpp: a body's parts in one order on every game */
void t_t1594_state_road();   /* suite_part8.cpp: wounds over STATE and HIT between two lists, a goat, a lost arm, another count */
void t_t1594_treat_road();   /* suite_part8.cpp: a bandage between two lists, and its confirmation */
void t_t1594_wiring();   /* suite_part8.cpp: every road that carries a part's number uses the order */
void t_t1282_next_turn();   /* suite_part8.cpp: a copy made knocked out takes the engine's next turn once, and leaves one turn a frame to others */
void t_t1282_wiring();   /* suite_part8.cpp: where the copy is noted, the one engine call at the safe point, its rows */
void t_t1223_dump_cage_list();   /* suite_part8.cpp: a cage's own list on the state dump's cage line */
void t_t1223_seat_keep();   /* suite_part8.cpp: a living person off the list of the cage or bed he is in */
void t_t1223_seat_keep_wiring();
void t_t1223_slave_stays_in_cage();   /* suite_part8.cpp */
void t_t1692_peeler_seat();   /* suite_part8.cpp */
void t_t1284_starve_roll();   /* suite_part8.cpp: a copy never collapses from hunger by its own game's roll */
void t_t1284_wiring();   /* suite_part8.cpp: the roll's hook, its rows, the word that ends with the owner's game */
void t_t1656_zero_serial();   /* suite_part8.cpp: a new handle's serial is never 0 */
void t_t1656_zero_serial_words();   /* suite_part8.cpp: TEST-ONLY sbstage zeroserial's words */
void t_t1656_zero_serial_wiring();   /* suite_part8.cpp: the four calls, the install, the count line */
void t_t1113_goal_rule();   /* suite_part8.cpp: whose words the panel's goal line shows */
void t_t1113_goal_lever();   /* suite_part8.cpp: TEST-ONLY panelshow goal's lines */
void t_t1113_goal_wiring();   /* suite_part8.cpp: the hook, its scope, the received goal, the lever */
void t_t1689_mount_record();   /* suite_part8.cpp: a record with and without a wall, there and back */
void t_t1689_mount_height();   /* suite_part8.cpp: the heights of three reports */
void t_t1689_wall_wait();   /* suite_part8.cpp: the wait for the wall ends once its area is laid */
void t_t1689_removed_reason();   /* suite_part8.cpp: an upgraded wall is never said to be dismantled */
void t_t1689_one_piece();   /* suite_part8.cpp: no re-key and no double */
void t_t1689_mount_wiring();   /* suite_part8.cpp: only turrets and lights, every road through the wall */
void t_t1689_mount_floor();   /* suite_part8.cpp: a turret on a mount whose wall the engine names as its house too */
void t_t1689_upgrade_undone();   /* suite_part8.cpp: an old wall a load brings back goes without its turrets */
void t_t1689_old_copy();   /* suite_part8.cpp: a copy an older version made too low, and a real second turret */
void t_t1689_old_spot();   /* suite_part8.cpp: what the search found there, low, right, several or none */
void t_t1689_wall_goes_on();   /* suite_part8.cpp: an upgrade an older version called a dismantle */
void t_t1689_remove_fields();   /* suite_part8.cpp: a waiting removal starts with every field at 0 */
void t_t1689_tie_state();   /* suite_part8.cpp: which wall a turret may stand on and when it is owed its tie */
void t_t1689_made_address();   /* suite_part8.cpp: a new building at a freed building's address is listed */
void t_t1689_moved_mark();   /* suite_part8.cpp: an older save's turret goes for the one its wall's upgrade moved */
void t_t1689_mount_pick();   /* suite_part8.cpp: which turret is whose after the engine moved them */
void t_t1224_handclick();   /* suite_part8.cpp: TEST-ONLY handclick - its words, frames, road, where the item is */
void t_t1224_handclick_wiring();   /* suite_part8.cpp: the lever in the test build only, its rows; the looting release line */
void t_t1224_bodydrop();   /* suite_part8.cpp: an item of a body another game runs, dropped - one pile, made by that game */
void t_t1684_town_pick();   /* suite_part8.cpp: which town of a name a squad's home town is */
void t_t1684_context();   /* suite_part8.cpp: the home town's placed key at the end of an announcement */
void t_t1684_record();   /* suite_part8.cpp: the home town's placed key in a squad's record */
void t_t1684_wiring();   /* suite_part8.cpp: the roads that give a home town ask one rule */
void t_t1684_who_set_it();   /* suite_part8.cpp: a home the engine gave is never overruled by the home building */
void t_t1246_path_scrub();   /* suite_part5.cpp: the Windows user name and the named folders leave every log; what stays; long odd texts */
void t_t1246_thread_wire();   /* suite_part5.cpp: REPORT_THREAD there and back; every bad form refused */
void t_t1246_limits();   /* suite_part5.cpp: one upload at a time, one a player in 10 minutes, six an hour, a thread once; the refusal lines */
void t_t1246_waiting();   /* suite_part5.cpp: a thread waits 30 minutes for its own world only; a report that holds the log already */
void t_t1246_newest_part();   /* suite_part5.cpp: the newest 20 MB, the zip under its limit, whole lines, scrubbed; a stop makes none */
void t_t1246_relay_choice();   /* suite_part5.cpp: a test game and a normal world server never meet; a test world server never reaches the real service */
void t_t1246_wiring();   /* suite_part5.cpp: the dispatch, the order of the checks, the stop, the one sender, the test mode handed over */
void t_t1686_hands();   /* suite_part8.cpp: a sleeping squad's records against the hands read off its bodies */
void t_t1686_wiring();   /* suite_part8.cpp */
void t_t1688_first_report();   /* suite_part8.cpp: the first outpost report after a load is whole and returns the outpost the save lacks */
void t_t1688_same_outpost();   /* suite_part8.cpp: an outpost founded again after a crash is the same one by its building's key */
int T1342ReadGoesOn(const std::string& store, unsigned type);   /* suite_part8.cpp: 1 = store.cpp ends its opening read by OpeningReadEnds alone, and a message of this type does not end it */
void t_t1342_opening_read();   /* suite_part8.cpp */
void t_t1342_map_first();   /* suite_part8.cpp */
void t_t1342_tables_first();   /* suite_part8.cpp */
void t_t1342_wiring();   /* suite_part8.cpp */
void t_t1688_key_looks();   /* suite_part8.cpp: a returned outpost's key given up only once its building could have been made */
void t_t1373_own_row_yields();   /* suite_part8.cpp: another player's live piece record over this game's own row */
void t_t1373_wiring();   /* suite_part8.cpp */
void t_t1373_saved_row();   /* suite_part8.cpp: the saved buildings list against the piece records, a change undone while a write is under way */
void t_t1373_saved_wiring();   /* suite_part8.cpp */
void t_t1648_hold();   /* suite_part8.cpp: god mode - blood and body parts never get worse, healing goes on */
void t_t1648_wounds();   /* suite_part8.cpp: which open wounds stop bleeding */
void t_t1648_wiring();   /* suite_part8.cpp: around the engine's medical step, own and copy; one wound code */
void t_t1638_lines();   /* suite_part8.cpp: which events get a log line, and which are summed up */
void t_t1014_serve_waits();   /* suite_part8.cpp: a box row asked of a game that cannot tell the box's writer yet waits for its area map */
void t_t1458_levers_dev_only();   /* suite_part8.cpp: the test switches are read in the TEST build only */
void t_t1700_pend_counts();   /* suite_part6.cpp: what counts as a change of the pending towns' inputs */
void t_t1700_pend_model();   /* suite_part6.cpp: listed again after a change = listed again on every frame; each omission is seen */
void t_t1700_pend_wiring();   /* suite_part6.cpp */
void t_t1722_reset_names(); void t_t1722_reset_bans_and_admins(); void t_t1722_reset_source_names();   /* suite_part6.cpp: what a reset does with every file of a world folder; the names read from the sources */
void t_t1226_stand_rate();   /* suite_part8.cpp: a person who stands is reported once a second at 15, 60 and 144 frames; the start in its own frame; the tail */
void t_t1226_stand_changes();   /* suite_part8.cpp: a fight, a fall, a push, an order, a turn: which change is reported when */
void t_t1226_delay_after_gap();   /* suite_part8.cpp: the replay delay and the replay of a start after standing reports */
void t_t1226_wiring();   /* suite_part8.cpp: replicate.cpp, combat.cpp, worldsync.cpp */
void t_t1703_sleeper_yields();   /* suite_part8.cpp: a squad asleep here goes for the game that runs it, and what keeps it */
void t_t1703_gone_stays();   /* suite_part8.cpp: a person another game runs is neither dropped nor told gone; a dead one still is */
void t_t1703_wiring();   /* suite_part8.cpp */
void t_t1693_yes_binds();   /* suite_part8.cpp: a yes to a game about to run a squad's people refuses every other game */
void t_t1693_yes_ends();   /* suite_part8.cpp: a yes that runs nobody binds nothing; release, delete, link close, restart */
void t_t1693_wiring();   /* suite_part8.cpp */
void t_t1301_copy_town();   /* suite_part6.cpp: which town a copy of another player's character stands in */
void t_t1301_copy_town_wiring();   /* suite_part6.cpp */
void t_t1301_carried_off();   /* suite_part6.cpp: which body gets the engine's 'kidnapped' mark, and where it is set */
void t_t1647_lookup();   /* suite_part3.cpp: a typed address that cannot be looked up ends the JOIN press at once, a re-dial's never does */
void t_t1695_cage_lift_rule();   /* test_main.cpp: whom a player's character takes out of a cage on the prisoner's own game */
void t_t1695_cage_lift_wiring();   /* test_main.cpp */
void t_t1695_cage_lift_menu();   /* test_main.cpp: Pick Up is offered on a person in a teammate's cage as in one's own */
void t_t1706_town_owner();   /* suite_part8.cpp: whose an outpost in a save is when it is loaded; its record read; a moved copy known again */
void t_t1706_wiring();   /* suite_part8.cpp */
void t_t1706_own_towns();   /* suite_part8.cpp: this player's towns put on the list the engine's clean-up passes over */
void t_t1706_kept_moved();   /* suite_part8.cpp: a kept outpost whose centre moved is not founded beside its kept town */
void t_t1706_loaded_copy();   /* suite_part8.cpp: a teammate's outpost from a save taken up without its label and matched by its reach */
void t_t1707_pack_click();   /* suite_part4.cpp: a right-click out of or into a worn backpack is paired as one off the own grid is */
void t_t1707_pack_wiring();   /* suite_part4.cpp */
void t_t1696_wiring();   /* suite_part8.cpp: an outpost founded again keeps its size */
void t_t1698_part_lines();   /* suite_part8.cpp: which part of a talk's line goes to the listener's game */
void t_t1698_part_wire();   /* suite_part8.cpp */
void t_t1698_part_once();   /* suite_part8.cpp: once and in order, through resends, a road that closes, a listener gone or handed over */
void t_t1698_part_wiring();   /* suite_part8.cpp */
void t_t1707_click_ends();   /* suite_part4.cpp: a stack split over two containers, a pack with no name, a count owed, a dropped click's origin */
void t_t1702_late_pieces();   /* test_main.cpp: a house bought and pieces built after their area was last saved are kept */
void t_t1702_sunk_and_replaced();   /* test_main.cpp: a turret that sank, a wall upgraded in place */
void t_t1702_changed_pieces();   /* test_main.cpp: a new owner, a removal, an earlier reset's list */
void t_t1702_real_records();   /* test_main.cpp: bytes a world server stored */
void t_t1702_quarter_turn();   /* test_main.cpp: furniture in a turned building */
void t_t1702_wiring();   /* test_main.cpp */
void t_t1699_load_decide();   /* suite_part8.cpp: a squad read from its record - the record's home town or the save's */
void t_t1699_first_of_name(); void t_t1699_owed_at_bind();   /* suite_part8.cpp: which town of a name is the first of the list */
void t_t1699_wiring();   /* suite_part8.cpp */
void t_t1705_meter(); void t_t1705_wire(); void t_t1705_verdict(); void t_t1705_line(); void t_t1705_book();   /* suite_part8.cpp: why the host's side was silent, in the log after a reconnect */
void t_t1705_wiring();   /* suite_part8.cpp */
void t_t1697_mount_owner(); void t_t1697_mount_stub();   /* test_main.cpp: a turret on a teammate's wall */
void t_t1697_wiring();   /* suite_part8.cpp */
void t_tips_words(); void t_tips_file(); void t_tips_order(); void t_tips_wiring();   /* suite_part8.cpp: the mod's tips in Kenshi's tutorial list */
void t_t1712_texts_fit(); void t_t1719_title_note();   /* suite_part5.cpp: three texts and their room; the title screen's note under the mod's windows */
void t_t1715_title_decide(); void t_t1715_title_answer(); void t_t1715_wiring();   /* suite_part5.cpp: the mods question on HOST GAME */
void t_t1709_slowest_says_who(); void t_t1709_no_press_no_name(); void t_t1709_vote_bytes(); void t_t1709_press_orders(); void t_t1709_still_holds(); void t_t1709_wiring();   /* suite_part8.cpp: who changed the world's speed under Slowest wins */
/* suite_part6.cpp: a world's saves */
void t_worldsave_names_notes(); void t_worldsave_list_prune(); void t_worldsave_file_rules(); void t_worldsave_while_running(); void t_worldsave_killed(); void t_worldsave_faults(); void t_worldsave_load(); void t_worldsave_load_killed(); void t_worldsave_load_halfway(); void t_worldsave_stage_mark(); void t_worldsave_prev_pair(); void t_worldsave_load_flushed(); void t_worldsave_repair_unread(); void t_worldsave_no_links_room(); void t_worldsave_money_hold(); void t_worldsave_rename(); void t_worldsave_merges(); void t_worldsave_wentback(); void t_worldsave_wiring(); void t_worldsave_sliced(); void t_worldsave_one_road();
void t_t1718_rows(); void t_t1718_press(); void t_t1718_open_letter(); void t_t1718_wiring();   /* suite_part8.cpp: Chat and Name tags on Kenshi's Controls page */
void t_t1724_marks(); void t_t1724_server_order(); void t_t1724_files_wire_reset(); void t_t1724_stays(); void t_t1724_list_ids(); void t_t1724_gun_parts(); void t_t1724_old_save(); void t_t1724_leaver(); void t_t1724_walk(); void t_t1724_game();   /* suite_part8.cpp: one base, one outpost for a faction */
void t_t1358_tell_reply(); void t_t1358_tell_line(); void t_t1358_tell_after(); void t_t1358_tell_wiring();   /* suite_part8.cpp: a mirrored talk's reply and closing line are told to other mods */
void t_t1714_kick_ban_rules(); void t_t1714_kick_ban_wiring();   /* suite_part8.cpp: an admin's KICK and BAN in the PLAYERS tab */
void t_wentback_decide(); void t_wentback_holds(); void t_wentback_save_squads(); void t_wentback_paths(); void t_wentback_gate(); void t_wentback_crew(); void t_wentback_box(); void t_wentback_wiring();   /* suite_part8.cpp: the join into a world that went back to an earlier save */
void t_swingat_note(); void t_swingat_choice(); void t_swingat_copy(); void t_swingat_wiring();   /* suite_part8.cpp: whom an own swing is at, as the other games are told */
void t_t1177_captor_wire(); void t_t1177_captor_ring(); void t_t1177_captor_keys(); void t_t1177_captor_text(); void t_t1177_captor_record(); void t_t1177_captor_late(); void t_t1177_captor_world(); void t_t1177_captor_moves(); void t_t1177_captor_wiring();   /* suite_part8.cpp: a prisoner run by another game knows who caged him */
void t_basefiles_unchanged(); void t_basefiles_changed(); void t_basefiles_unknown_version(); void t_basefiles_unread(); void t_basefiles_old_world(); void t_basefiles_words(); void t_basefiles_wiring();   /* suite_part8.cpp: Kenshi's own four data files in the same-mods check */
void t_modwhole_compare(); void t_modwhole_old_form(); void t_modwhole_late(); void t_modwhole_shown(); void t_modwhole_hand_edit(); void t_modwhole_same_file(); void t_modwhole_redial(); void t_modwhole_refusal(); void t_modwhole_wiring();   /* suite_part8.cpp: the mod files read in full, and a world's list of the old form (modlist.h) */
void t_modinput_words(); void t_modinput_press(); void t_modinput_imports(); void t_modinput_wiring();   /* suite_part8.cpp: the TEST-ONLY modkeys lever */
void t_worldplayed_named(); void t_worldplayed_listed(); void t_worldplayed_wiring();   /* suite_part8.cpp: when a world was last played, read by name */
void t_talkvisit_site(); void t_talkvisit_choice(); void t_talkvisit_wiring(); void t_raidrec_lists();   /* suite_part8.cpp: whose outpost a talk's visit or attack comes to */
void t_campowner_rule(); void t_campowner_record(); void t_campowner_mark(); void t_campowner_near(); void t_campowner_reset(); void t_campowner_pick(); void t_campowner_list(); void t_campowner_unlisted(); void t_campowner_swapped(); void t_campowner_levers(); void t_campowner_wiring();   /* suite_part8.cpp: a camp's piece that loads as a player's is given back, a player's own piece stays */
/* suite_part8.cpp: a house a character does not get into, and the Havok.log lines of a report */
void t_housein_walk(); void t_housein_caps(); void t_housein_why(); void t_housein_line(); void t_housein_wiring(); void t_havoklines_pick(); void t_havoklines_paths(); void t_havoklines_budget();
void t_matehouse_food_town();   /* suite_part8.cpp: a teammate's house in an NPC town feeds this player's characters */
void t_areawait_burst(); void t_areawait_two_ring(); void t_areawait_three_ring(); void t_areawait_stale(); void t_areawait_reask(); void t_areawait_pass(); void t_areawait_alone(); void t_areawait_settle(); void t_areawait_write_write(); void t_areawait_write_lease(); void t_areawait_round_settle(); void t_areawait_round_healthy(); void t_areawait_first_ask(); void t_areawait_claim(); void t_areawait_marks(); void t_areawait_diverged_relink(); void t_areawait_wiring();   /* suite_part8.cpp: two games loading at one moment never wait for each other for ever */
void t_bodymatch_files(); void t_bodymatch_shared_names(); void t_bodymatch_mod_races(); void t_bodymatch_cannot_tell(); void t_bodymatch_states(); void t_bodymatch_lines(); void t_bodymatch_wiring();   /* suite_part8.cpp: a person drawn as another race or sex than recorded is written in the log */
}   /* namespace suite */

#endif
