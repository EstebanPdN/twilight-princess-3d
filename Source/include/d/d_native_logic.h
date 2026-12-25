#ifndef D_NATIVE_LOGIC_H
#define D_NATIVE_LOGIC_H

// Native New 3DS: cheaper game logic and draw-phase maths with the same
// results. Every rule here gives the original values bit for bit; each one has
// a switch and a verify mode that runs the original next to it, counts the
// differences and keeps the original result.
//
//   procindex  fpcEx_SearchByID (fopAcM_SearchByID and every search of a
//              process by id) reads an id table kept by the layer queues
//              instead of walking every process of every layer. The table
//              mirrors exactly the processes the walk can reach.
//   actorindex fopAcM_SearchByID and fopAcM_SearchByName (fpcSch_JudgeByID and
//              fpcSch_JudgeForPName on the actor list, fopAcIt_Judge) read
//              tables kept where an actor enters and leaves the actor list
//              (f_op/f_op_actor_index.h): the actor with the id, the first
//              actor of the name in list order. Other judges still walk.
//   frsqrte    the GameCube estimate frsqrte (JMAFastSqrt, PSVECMag,
//              PSVECNormalize, PSVECDistance) from 32-bit integer work for
//              positive normal floats (dolphin/ppc_math.h; proven on all of
//              them).
//   fmaf       newlib's fmaf ((float)((double)a * b + c) on the 3DS) inline in
//              PSVECSquareMag and ppc_rsqrte.
//   rnd        the random generators' fmodf(x, 1) as x - trunc(x)
//              (c_math.cpp; proven on every float with |x| < 2^31).
//   math       frsqrte, fmaf and rnd together.
//   kytag12    the twilight mist (KYTAG12, up to 2000 particles per tick)
//              reads the point lights and dark-mist spheres from compact lists
//              made once per tick, and Link's wolf form and the event state
//              once per tick: nothing in its particle loop changes them.
//   mistlane   the same mist: its particles that only sway and fall, out of
//              reach of Link, the lights and the dark mists (nearly all, on
//              most ticks), are moved in runs by a loop of their own; every
//              other one keeps the original loop's body. Same values, same
//              random numbers in the same order (d_a_kytag12.cpp; needs
//              kytag12). 2 = both ways, each particle compared.
//   split      measurement only (default 0, not changed by none/verify): the
//              profiled pictures time collision corrections (acch.s.*) and
//              the collider checks (cc.s.*) in sections one after another
//              instead of the nested per-query scopes (d_tick_profile.h), and
//              print the cost of one timer (profile.emptyPair).
//   ccpre      push colliders (cCcS::ChkCo): a cylinder/sphere pair that
//              passes the area test is tested first with the function its
//              CrossCo would reach, on the live shapes; "no cross" leaves the
//              pair out before ChkNoHitCo and the virtual dispatch
//              (c_cc_s.cpp). Same pairs, same hits, same order.
//   ccbox      push colliders again: the box of each cylinder and
//              sphere stands in a list, and the pairs loop goes from one
//              collider that touches the first one's box to the next; the
//              others would get a no from CrossCo (c_cc_s.cpp; I-LOGIC-34,
//              Tools/3ds/test_repeated_work.py pushes). 2 = verify: every pair
//              is looked at as before, and the boxes of each that hits must
//              touch.
//   chainrest  the six chains of a locked door (OBJ_KEYHOLE, 12 to
//              16 links each, solved from both ends on every tick) come to rest,
//              bit for bit, some twenty ticks after they were last disturbed. A
//              chain that came out as it was stays as it stands until the lock
//              moves, the chain is hit or rolled into, or the lock opens
//              (d_a_obj_keyhole.cpp; I-LOGIC-35, Tools/3ds/test_repeated_work.py
//              chains). 2 = verify: every chain is calculated, and one at rest
//              must come out with the same places, angles and link matrices.
//   shoprest   Hena's fishing shop (FSHOP, room 86): the 48 lures
//              on the wall without a sway, the three rods and the boards of the
//              marble game that keep their place are left as they stand: their
//              matrices and collision meshes would come out the same
//              (d_a_mg_fshop.cpp; I-LOGIC-37, Tools/3ds/test_repeated_work.py
//              shop). 2 = verify: all are placed as before, and the sum of what
//              one at rest writes must not change.
//   weeds      The 60 weeds in the shop's tank, 14 links each, sway
//              on every tick. A link's two angles come from one entry each of
//              cM_atan2s' table and move its end without a matrix, two weeds
//              side by side; only fish that move near a weed's clump are asked
//              whether they touch it (d_a_mg_fshop.cpp; I-LOGIC-38, same test).
//              2 = verify: the old way next to it, which counts.
//   lines      The lines of the 3D line materials (ropes, reins,
//              hair, threads, the shop's weeds) are sent to the thread that
//              draws as the points they go through; it makes the strips update()
//              made and lights their vertices (m_Do_ext.cpp nativeLines,
//              platforms/3ds/native/lines.hpp; I-LOGIC-39,
//              Tools/3ds/test_repeated_work.py lines). 2 = verify: the strips
//              are made and drawn as before, and each corner is compared with
//              what the points give.
//   snowlane   The flakes of the blowing snow in Snowpeak Ruins
//              (KYTAG13, up to 500 on every tick) that fall or fade, and do not
//              start again on this tick, are moved eight at a time by a loop of
//              their own, with their random numbers drawn in fours and no roots
//              (d_a_kytag13.cpp; I-LOGIC-42, Tools/3ds/test_repeated_work.py
//              snow). 2 = verify: each flake goes through the original's body
//              too, which counts, and is compared with it.
//   snowdraw   Of a flake of snow, falling or blowing, a picture
//              first asks by its centre whether a quad can show at all, and
//              only for one that can works out its size, its colour and, near
//              the picture's upper or lower edge, its corners
//              (KyrSnowflakes, d_kankyo_rain.cpp; I-LOGIC-43,
//              Tools/3ds/test_repeated_work.py snowdraw). The records are the
//              original's, in its order. 2 = verify: the original's loop draws,
//              and each flake's records are compared with its.
//   atgroups   the targets an attack can reach by its group bits come from a
//              bit list, in the same order; the list is dropped at the first
//              pair that gets as far as the shapes (c_cc_s.cpp). 2 = every
//              pair is looked at as before and each skip checked.
//   fishhook   Each fish (MG_FISH) asks on every tick whether one of
//              them is on a hook, and asked all the others for it. The first of
//              a tick makes a list of them anyway and now notes it;
//              the two places that put a fish on a hook say so too
//              (d_a_mg_fish.cpp, d_a_mg_rod.cpp; I-LOGIC-60,
//              Tools/3ds/test_repeated_work.py hooks). 2 = verify: the fish asks
//              all, and must find none where the note says none.
//   doorevents A door (DOOR20) that waits asks on every tick for its
//              events by their names, among all that are loaded: 23 to 26 searches
//              for the same answers. They are kept while no list of events comes
//              or goes, the door keeps its room and Link his form
//              (d_a_door_shutter.cpp; I-LOGIC-61,
//              Tools/3ds/test_repeated_work.py doors). 2 = verify: the door asks,
//              and the kept answers must be the same.
//   crrskip    dBgS_Acch::CrrPos of a still door (DOOR20) or carried object
//              (Obj_Carry): a call whose complete input (the acch, its wall
//              circles, the actor's position, old position, speed, angles) is
//              byte-identical to its last call, while no collision object its
//              queries could reach has changed (slot versions, d_bg_s.cpp),
//              gets that call's stored output (d_bg_s_acch.cpp). Default off
//              until the verify tour accepts it; 2 = make every call and
//              compare all output bytes.
//   crrall     crrskip for every other actor profile: an idle
//              actor's identical CrrPos call gets its stored output under the
//              same conditions as crrskip. Each profile's first 8 stored hits
//              are made and compared before any is served, then 1 hit in 16;
//              a profile whose output ever differs is never served again
//              (d_bg_s_acch.cpp). 2 = make and compare every call.
//   envelope   skin (envelope) matrices: each joint's world x inverse-bind
//              product is made once per model and calculation instead of
//              once per envelope that uses the joint, and the inverse-bind
//              matrices are read in host order (converted once per model
//              data). Same operations on the same values: bit-identical.
//   gdwrite    display-list commands written by J3D and GD (material diffs and
//              loads, texture, light and matrix commands) as one run of bytes
//              per command with one read of the thread's current list, instead
//              of one read (a call on the ARM11) per byte. Same bytes, same
//              order; a command that does not fit takes the per-byte path.
//              No verify mode (2 = on); the host test gd_native_test compares
//              both writers on every command kind and at every list end.
//   drawcalc   Midna's demo face (FC_blend, a blend-shape mesh entered while
//              FLG0_UNK_10 is set: 13 to 17 ms a calc in the emulator during
//              the puppet-Zelda fight, 16 ms a tick on the console) is
//              calculated in her draw method just before it is entered, so
//              once per drawn picture and not on ticks that draw nothing or
//              while Midna is not drawn. Same base matrix, same weights: the
//              deform makes every covered vertex from the blend keys and the
//              animation's weights, nothing from the last calc, and nothing in
//              the logic reads the face. Verify (drawcalc=2) calculates it in
//              the execute as the original and again in the draw method, and
//              compares hashes of the vertices, normals and joint matrices.
//   anmcache   the player's and Midna's animation loads (daPy_anmHeap_c::
//              loadData) read a file of the AlAnm ARAM archive into their
//              buffer: the ARAM chunk reads and the Yaz0 decode, whose frees
//              hand the second-core worker's remaining shapes to the game
//              thread during the overlap. The bytes a read wrote and its size
//              are kept by file index and buffer size in a 1 MiB ring taken
//              once from the zelda heap (runtime/logic_anm_cache.hpp); a later
//              read of the same file into a buffer of the same size copies
//              them. The archive never changes once mounted. Verify
//              (anmcache=2) reads every file the original way and compares
//              size and bytes with what is kept.
//   anmheap    the freeAll of a player animation heap in that load
//              (daPy_anmHeap_c::setAnimeHeap from loadData) does not hand the
//              second-core worker's remaining shapes to the game thread. The
//              heap holds only the animation objects J3DAnmLoaderDataBase
//              makes there (bck, btp, btk, brk), read by the joint and material
//              calcs on the game thread; a queued shape reads register words,
//              arrays, display lists and textures, none of them in that heap.
//              The free still ends every array proof (the heap epoch), and
//              freeAll changes no heap bounds or tree link the worker's proofs
//              walk. Same shapes drawn, only by the worker. No verify mode.
//   calcwait   J3DModel::calc of a model whose vertex arrays the CPU rewrites
//              (blend shapes, CPU skinning, vertex colours) waited for the
//              second-core worker to finish the last picture's shapes
//              (syncGxOverlap(4)) on every calc. Each of those writers swaps a
//              pair of arrays and writes the one the previous calc did not, so
//              the first calc of a model after the painter started writes
//              arrays that the painted shapes do not read; only a second calc
//              of the model in the same picture comes back to them and waits.
//              Verify (calcwait=2) waits as before and checks, for every first
//              calc, that no array written is one the painted shapes read.
//   rdjoints   an ordinary Bulblin (E_RD, d_a_e_rd.cpp) on a logic tick whose
//              picture is not drawn, outside a blend and an event, makes only
//              the joints the game reads on such a tick and their parents (15
//              of 26); the others keep their last matrices, and the pose the
//              morph keeps for them is made from the recorded animation and
//              frame when a blend starts. A picture that draws the Bulblin
//              after such a calc first gets the whole calc of that tick, made
//              from the recorded animation, frame, base matrix and joint
//              callback inputs. Verify (rdjoints=2) makes the whole calc as
//              the original and compares every read joint, the kept pose and
//              the whole calc the draw would make, bit for bit. While
//              culljoints is on, that rule takes the Bulblins and this rests.
//   crowd      verify only (crowd=2): the walkers of features::crowdJoints
//              (d/d_native_crowd.h) make their joints on every tick as the
//              original, and each shortcut the rule would take is made beside
//              it and compared: the pose kept at setAnm, the matrices a calc in
//              the draw method makes, and the eyePos estimate (its error in
//              units). crowd=0|1 leave the rule to features.txt.
//
//   jointmask  (package logic) a model animated by a morph
//              (mDoExt_McaMorfSO) on a logic tick whose picture is not drawn
//              makes only the joints the game reads before the model's next
//              calc, and their parents. What is read is learned per model data
//              and calling profile: the first 8 eligible calcs are whole calcs
//              whose reads (J3DModel::getAnmMtx/setAnmMtx) are recorded; the
//              next 8 and then 1 in 64 are verify calcs (the partial calc,
//              then the whole calc that stays, compared bit for bit on the
//              joints made; at the model's next calc or draw the whole calc
//              that could still be owed is compared); a mismatch bans the slot
//              for the run, a later read of a joint left out only makes that
//              joint one of those made. A served
//              partial calc keeps its inputs (animation, frame, base matrix
//              and scale): a read of a joint it left out, a draw of the model
//              (entry, viewCalc) or a blend start first makes the whole calc of
//              that tick from them, and the joints it made keep whatever the
//              game wrote to them. A record still pending after 64 ticks is
//              reused only when the process that made it is gone, or after its
//              whole calc. Only models without joint callbacks, morph
//              callbacks, CPU-written arrays or a calc callback, outside a
//              blend and an event (m_Do_ext.cpp). 2 = verify every eligible
//              calc. On by default (verify: 0 mismatches in 13 rooms).
//   restdeco   tier (a) of the far-logic rule, decorative parts (2026-12-03,
//              package logic): the mane of a shadow beast (E_S1, 22 strands
//              of 16 points, read only by its draw method) does not move on a
//              tick after a picture the beast was not drawn in; the random
//              generator and calc_mtx are left as the whole update leaves
//              them, so the game state is the same. The draw method moves a
//              rested mane with its root and starts it from rest. What a
//              player could see: the strands' swing in the first pictures after
//              the beast comes into view again. Off by default. 2 = verify:
//              the whole update runs and must leave the beast's bytes outside
//              the mane, both random generators and calc_mtx as the rest
//              would leave them.
//   tobylist   (package logic) the leaf tiles of the Forest Temple
//              (OBJ_TOBY, d_a_obj_toby.cpp) search every process two or three
//              times per tile and tick (an E_HZ waiting under the tile, a
//              charged boomerang or a flying E_MK_BO, an exploding bomb). The
//              judges only read state that nothing changes while the tiles
//              run, and they can only answer for those four names: one walk
//              per execute keeps those actors in the walk's order, and each
//              search asks the judge of the list (the same first answer).
//              2 = verify: each search also walks as the original, which
//              answers.
//   namesearch a search of every process whose judge only takes
//              notice of actors of a few names (fpcM_SearchNamed: waterfalls
//              looking for bombs and arrows, and the other searches the review
//              of 2026-12-21 measured) asks the judge of those actors alone,
//              from a list of all processes kept in the walk's order until one
//              enters or leaves a layer (f_pc_executor.cpp). Only a diagnostics
//              build reads the switch: 0 = every search walks; 2 = verify: the
//              walk answers and must meet the listed processes in their order.
//   slotboxes  every collision query walks a list of the objects
//              registered in the collision world that holds their boxes side by
//              side (runtime/collision_reuse.hpp UsedSlots) and stops only at
//              those its reach meets; the tests of today follow for these
//              (d_bg_s.cpp). Only a diagnostics build reads the switch: 0 =
//              every registered object is asked, each for the box it keeps;
//              2 = verify: that walk answers, and every object its box test
//              lets through must be one the list stops at.
//   searchlist (measurement 2026-12-03) the census prints the process and actor
//              judge searches with their callers, nodes walked and time.
//   nodrawtick (off by default) the actors' "not drawn" condition on a
//              logic tick that enters no draw lists: after the logic-only
//              pass's camera matrices, the draw tags are walked as in
//              dScnPly_Draw and every actor gets fopAc_Draw's test without its
//              draw method (fopAc_LogicOnlyNotDrawn, f_op_actor.cpp), so each
//              tick's logic reads the condition of the tick before, as on the
//              GameCube, not of the previous picture. 2 = count only: the test
//              is made and its differences from the condition the logic reads
//              are counted ("Native logic nodrawtick"), nothing is written.
//              Not exact against today's 3DS by design: it changes the game
//              state toward the GameCube's (Tools/3ds/test_not_drawn_ticks.py).
//   bgwait     a collision mesh that turns while it has no slot
//              in the checks (the blades of a fast fan, d_a_obj_fan.cpp) takes
//              its matrices and leaves vertices, planes and boxes for the first
//              Move that needs them: a turn makes them all from the source
//              vertices, so the last one alone gives what every tick gave
//              (Tools/3ds/test_repeated_work.py blades). No verify mode.
//   jointwalk  the walk over a model's joints puts the matrix and
//              the scales back only where something reads them, and stores a
//              joint's matrix to both its places at once (J3DJoint.cpp; I-LOGIC-32,
//              Tools/3ds/test_repeated_work.py bones). No verify mode; only a
//              diagnostics build reads the switch (0 = the original's walk for
//              whole calcs).
//   drawvalues a native draw's material values take a short way
//              where they are the usual ones: a falloff read as bits, a colour
//              whose four parts are bytes copied whole, the one scene light a
//              slot without a light object asks for, no search for warps in a
//              material without indirect stages. All others go through the
//              former tests (nativeGameParameters, J3DModel.cpp; I-LOGIC-36,
//              Tools/3ds/test_repeated_work.py values). No verify mode; only a
//              diagnostics build reads the switch.
//   actorlights the six lights a model takes from its actor's room
//              (dKy_setLight_nowroom_actor, d_kankyo.cpp) are the last answer
//              of that room where the view, the room's lights and switches, the
//              sky and the effect lights are the same, all compared by value;
//              the original works them out for every model an actor draws, 69
//              times a picture in the fishing shop (I-LOGIC-40,
//              Tools/3ds/test_repeated_work.py rooms). Verify works them out
//              too and compares. Only a diagnostics build reads the switch.
//   posework   the pose of an animated model with the same values
//              for less work (I-LOGIC-41, Tools/3ds/test_repeated_work.py pose):
//              a curve is asked where it stood last before it is searched, and a
//              rotation is searched and prepared in whole numbers
//              (J3DAnimation.cpp); the matrix of a joint of scale one is made in
//              registers and stored to both its places (J3DJoint.cpp); a
//              morph's quaternions are made when a blend asks for them
//              (m_Do_ext.cpp); the skin products read the file's words
//              (J3DMtxBuffer.cpp). Verify makes each the former way too and
//              compares. Only a diagnostics build reads the switch.
//   culljoints (off by default) jointmask on a logic tick that
//              draws, for an actor that was not drawn in the last picture
//              (fopAcCnd_NODRAW_e at its execute): the morph of its own model
//              (the one its culling box follows, fopAcM_GetMtx) makes only the
//              joints the game reads and their parents. Same learning, verify
//              and catch-up as jointmask: an entry, viewCalc or calcMaterial of
//              the model (the actor came into view, or anyone draws it), a read
//              of a joint left out, or a blend start first makes the whole calc
//              of that tick from the recorded animation, frame, base matrix,
//              scale and the actor's fields its joint callback reads (E_KR and
//              E_YR turn them again after the calc). Only profiles reviewed for
//              reads that bypass getAnmMtx and for joint callbacks that touch
//              only their own joint (m_Do_ext.cpp cullFields): 14 kinds of
//              enemy without callbacks and 21 with them, and the 54 kinds of
//              villager that share daNpcT_c's callback (d_a_npc.cpp) while no
//              second animation plays. Those with callbacks, seen or not, also
//              become jointmask's on the ticks that draw nothing.
//              Tools/3ds/test_repeated_work.py joints runs the rule beside the
//              original. 2 = verify every eligible calc.
//   hiddenmidna jointmask on every logic tick while nothing shows
//              Midna, as wherever Link is human (d_a_midna.cpp nativeHidden):
//              of her 29 joints the head, the first of the hair and their
//              parents are made, and what hangs on the others (mask, hands,
//              hair hand, the light under her shadow) is not placed. Same
//              learning, verify and catch-up as jointmask, from the fields her
//              callbacks read (nativeJointFields), and the whole calc owed is
//              also made before one of her two animations is overwritten in its
//              buffer (daPy_anmHeap_c::loadData). A draw that finds the parts
//              unplaced places them; none is expected (I-LOGIC-44,
//              Tools/3ds/test_repeated_work.py joints). Verify compares every
//              calc; its counts are the jointmask line's.
//   objrest    a pot, box, barrel or skull that stands still
//              (d_a_obj_carry.cpp carry_tick) makes only what others see of it:
//              its colliders, where Link's hands find it, the shared answer of its
//              ground query. A tick that left every byte of it alone stands for the
//              next ones while its place, turn, speeds and size are the same,
//              nothing hits, pushes, holds or rolls beside it, and the collision
//              world round it has not changed (slot versions, d_bg_s.cpp, as
//              crrskip). Verify makes the whole tick and compares (I-LOGIC-45,
//              Tools/3ds/test_repeated_work.py pots).
//   rodground  (off by default) the fishing line (MG_ROD,
//              line_control1 and line_control1_u) asks the ground height under
//              each of its 99 points on every tick (dBgS_GndChk from the point's
//              last position plus 50). A point whose query position is
//              byte-identical to its query of the tick before gets that
//              tick's answer while no collision object that could answer in
//              the XZ box of the stored queries has changed (slot versions,
//              d_bg_s.cpp, as crrskip). The check object is a local one whose
//              only use is the returned height. 2 = verify: every query is made
//              and a stored answer that would have been served is compared.
//   farrest    (off by default; NOT exact) far-logic tier for
//              reviewed profiles beyond features::farLogic's fish: the actor
//              skips its execute like an original NOEXEC actor while it was
//              not drawn (f_op_actor.cpp fopAc_farLogicRests). E_SG (skullfish,
//              d_a_e_sg.cpp daE_SG_FarRest): idle wandering (ACT_MOVE, mode
//              idle or active), no event, the player more than 3000 units away
//              in XZ, no wooden box (OBJ_KBOX) in the room and no fishing hook
//              in the water it would swim to. What a player could notice: a
//              fish out of view keeps its place and swim phase instead of
//              wandering, and when it comes into view it swims on from there;
//              it draws no random numbers meanwhile, so the global random
//              sequence differs for every later caller; it has no collider
//              while it rests. 2 = count only: the rule is asked and counts the
//              fish that would rest, and nothing rests.
//   pcensus    measurement only (default 0): the per-profile census (execute
//              and joint calc time of every process profile, drawn and undrawn
//              ticks apart) and the section timers (particles, collider and
//              background moves, judge searches, audio) time every picture;
//              with 0 they time the profiled pictures only (one in 30 and the
//              test's profile phase).
//
// sdmc:/3ds/zeldatp/logic.txt, read once at the first use: words separated
// by spaces or lines. "none" turns every rule off, "verify" turns
// every rule on in verify mode; then "key=value" for one rule:
// procindex actorindex envelope frsqrte fmaf rnd math kytag12 mistlane ccpre ccbox chainrest shoprest weeds lines snowlane snowdraw fishhook doorevents crrskip crrall gdwrite drawcalc anmcache
// anmheap calcwait rdjoints jointmask culljoints restdeco tobylist namesearch slotboxes bgwait jointwalk drawvalues actorlights posework hiddenmidna objrest nodrawtick rodground farrest, each =0|1|2
// (0 off: the original code path; 1 on; 2 verify). Every rule's state
// before logic.txt is read (boot, first actors) is off., census=0|1 (the
// "Native logic ..." lines every 300 drawn pictures; without the word it is on
// only in the diagnostics build, DUSK_GAME_DIAGNOSTICS, or with a verify mode,
// which reports through it), pcensus=0|1.

#include <cstring>

namespace dNativeLogic {

enum Mode { Off = 0, On = 1, Verify = 2 };

struct Config {
    unsigned char procIndex = On;
    unsigned char actorIndex = On;
    unsigned char envelope = On;
    unsigned char frsqrte = On;
    unsigned char fmaf = On;
    unsigned char rnd = On;
    unsigned char kytag12 = On;
    unsigned char mistLane = On;
    unsigned char ccPre = On;
    unsigned char ccBox = On;
    unsigned char chainRest = On;
    unsigned char shopRest = On;
    unsigned char weeds = On;
    unsigned char lines = On;
    unsigned char snowLane = On;
    unsigned char snowDraw = On;
    unsigned char fishHook = On;
    unsigned char doorEvents = On;
    // On after a verify tour of 30 zones (seed 54737253):
    // 259,763 skipped calls compared with the original CrrPos, 0 mismatches.
    unsigned char crrSkip = On;
    unsigned char crrAll = On;
    unsigned char gdWrite = On;
    unsigned char drawCalc = On;
    unsigned char anmCache = On;
    unsigned char anmHeap = On;
    unsigned char calcWait = On;
    unsigned char rdJoints = On;
    unsigned char crowdVerify = Off;
    // Off in a play build: the picture that prints it took 2.05 ms more
    // (median of 605 on the console).
#if defined(DUSK_GAME_DIAGNOSTICS)
    bool census = true;
#else
    bool census = false;
#endif
    bool split = false;
    bool tlsCache = false;
    // Package logic. jointmask On: verify tours of 13 rooms with
    // enemies and NPCs (Forest Temple, Hyrule Field room 5), 0 mismatches;
    // restdeco Off: it changes the picture (see its line above).
    unsigned char jointMask = On;
    unsigned char restDeco = Off;
    bool profileCensus = false;
    // On: exact by construction; verify tour of the 13 Forest Temple rooms,
    // 7 with OBJ_TOBY: 574,946 searches compared, 0 mismatches.
    unsigned char tobyList = On;
    // On: the list is the walk (Tools/3ds/test_repeated_work.py searches).
    unsigned char nameSearch = On;
    // On: the list passes over an object only when its exact box test refuses
    // it (Tools/3ds/test_repeated_work.py walks).
    unsigned char slotBoxes = On;
    unsigned char bgWait = On;
    unsigned char jointWalk = On;
    unsigned char drawValues = On;
    unsigned char actorLights = On;
    unsigned char poseWork = On;
    unsigned char hiddenMidna = On;
    unsigned char objRest = On;
    // Off until the console's same-run A/B (ab=logic:nodrawtick).
    unsigned char noDrawTick = Off;
    // Off until a verify tour (culljoints=2) shows 0 mismatches.
    unsigned char cullJoints = Off;
    unsigned char rodGround = Off;
    // Not exact (see farrest above): off; 2 counts only.
    unsigned char farRest = Off;
    unsigned char atGroups = On;
};

inline int parseConfig(const char* text, Config& c) {
    int refused = 0;
    char word[64];
    const char* at = text;
    while (*at != '\0') {
        while (*at == ' ' || *at == '\t' || *at == '\r' || *at == '\n' || *at == ';') {
            ++at;
        }
        unsigned n = 0;
        while (at[n] != '\0' && at[n] != ' ' && at[n] != '\t' && at[n] != '\r' && at[n] != '\n' &&
               at[n] != ';') {
            ++n;
        }
        if (n == 0) {
            break;
        }
        const unsigned kept = n < sizeof(word) - 1 ? n : unsigned(sizeof(word) - 1);
        std::memcpy(word, at, kept);
        word[kept] = '\0';
        at += n;
        if (!std::strcmp(word, "none") || !std::strcmp(word, "off")) {
            c.procIndex = c.actorIndex = c.envelope = c.frsqrte = c.fmaf = c.rnd = c.kytag12 = c.mistLane = c.ccPre = c.ccBox = c.chainRest = c.shopRest = c.weeds = c.lines = c.snowLane = c.snowDraw = c.fishHook = c.doorEvents =
                c.crrSkip = c.crrAll = c.gdWrite = c.drawCalc = c.anmCache = c.anmHeap = c.calcWait = c.rdJoints = c.crowdVerify = Off;
            c.tlsCache = false;
            c.jointMask = c.restDeco = c.tobyList = c.nameSearch = c.slotBoxes = c.bgWait = c.jointWalk = c.drawValues = c.actorLights = c.poseWork = c.hiddenMidna = c.objRest = Off;
            c.cullJoints = c.rodGround = c.farRest = Off;
            c.atGroups = Off;
            c.noDrawTick = Off;
            continue;
        }
        if (!std::strcmp(word, "verify")) {
            c.procIndex = c.actorIndex = c.envelope = c.frsqrte = c.fmaf = c.rnd = c.kytag12 = c.mistLane = c.ccPre = c.ccBox = c.chainRest = c.shopRest = c.weeds = c.lines = c.snowLane = c.snowDraw = c.fishHook = c.doorEvents =
                c.crrSkip = c.crrAll = c.gdWrite = c.drawCalc = c.anmCache = c.anmHeap = c.calcWait = c.rdJoints = c.crowdVerify = Verify;
            c.jointMask = c.tobyList = c.nameSearch = c.slotBoxes = c.actorLights = c.poseWork = c.hiddenMidna = c.objRest = c.restDeco = Verify;
            c.noDrawTick = Verify;
            c.cullJoints = Verify;
            c.rodGround = Verify;
            c.farRest = Verify;
            c.atGroups = Verify;
            c.census = true;
            continue;
        }
        const char* eq = std::strchr(word, '=');
        if (eq == nullptr || eq[1] < '0' || eq[1] > '2' || eq[2] != '\0') {
            refused++;
            continue;
        }
        const unsigned char value = (unsigned char)(eq[1] - '0');
        const unsigned keyLength = unsigned(eq - word);
        if (value == Verify) {
            c.census = true;
        }
        if (keyLength == 9 && !std::memcmp(word, "procindex", 9)) {
            c.procIndex = value;
        } else if (keyLength == 10 && !std::memcmp(word, "actorindex", 10)) {
            c.actorIndex = value;
        } else if (keyLength == 8 && !std::memcmp(word, "envelope", 8)) {
            c.envelope = value;
        } else if (keyLength == 4 && !std::memcmp(word, "math", 4)) {
            c.frsqrte = c.fmaf = c.rnd = value;
        } else if (keyLength == 7 && !std::memcmp(word, "frsqrte", 7)) {
            c.frsqrte = value;
        } else if (keyLength == 4 && !std::memcmp(word, "fmaf", 4)) {
            c.fmaf = value;
        } else if (keyLength == 3 && !std::memcmp(word, "rnd", 3)) {
            c.rnd = value;
        } else if (keyLength == 7 && !std::memcmp(word, "kytag12", 7)) {
            c.kytag12 = value;
        } else if (keyLength == 8 && !std::memcmp(word, "mistlane", 8)) {
            c.mistLane = value;
        } else if (keyLength == 5 && !std::memcmp(word, "ccpre", 5)) {
            c.ccPre = value;
        } else if (keyLength == 5 && !std::memcmp(word, "ccbox", 5)) {
            c.ccBox = value;
        } else if (keyLength == 9 && !std::memcmp(word, "chainrest", 9)) {
            c.chainRest = value;
        } else if (keyLength == 8 && !std::memcmp(word, "shoprest", 8)) {
            c.shopRest = value;
        } else if (keyLength == 5 && !std::memcmp(word, "weeds", 5)) {
            c.weeds = value;
        } else if (keyLength == 5 && !std::memcmp(word, "lines", 5)) {
            c.lines = value;
        } else if (keyLength == 8 && !std::memcmp(word, "snowlane", 8)) {
            c.snowLane = value;
        } else if (keyLength == 8 && !std::memcmp(word, "snowdraw", 8)) {
            c.snowDraw = value;
        } else if (keyLength == 8 && !std::memcmp(word, "fishhook", 8)) {
            c.fishHook = value;
        } else if (keyLength == 8 && !std::memcmp(word, "atgroups", 8)) {
            c.atGroups = value;
        } else if (keyLength == 10 && !std::memcmp(word, "doorevents", 10)) {
            c.doorEvents = value;
        } else if (keyLength == 7 && !std::memcmp(word, "crrskip", 7)) {
            c.crrSkip = value;
        } else if (keyLength == 6 && !std::memcmp(word, "crrall", 6)) {
            c.crrAll = value;
        } else if (keyLength == 7 && !std::memcmp(word, "gdwrite", 7)) {
            c.gdWrite = value;
        } else if (keyLength == 8 && !std::memcmp(word, "drawcalc", 8)) {
            c.drawCalc = value;
        } else if (keyLength == 8 && !std::memcmp(word, "anmcache", 8)) {
            c.anmCache = value;
        } else if (keyLength == 7 && !std::memcmp(word, "anmheap", 7)) {
            c.anmHeap = value;
        } else if (keyLength == 8 && !std::memcmp(word, "rdjoints", 8)) {
            c.rdJoints = value;
        } else if (keyLength == 8 && !std::memcmp(word, "calcwait", 8)) {
            c.calcWait = value;
        } else if (keyLength == 5 && !std::memcmp(word, "crowd", 5)) {
            c.crowdVerify = value == Verify ? Verify : Off;
        } else if (keyLength == 6 && !std::memcmp(word, "census", 6) && value <= 1) {
            c.census = value != 0;
        } else if (keyLength == 5 && !std::memcmp(word, "split", 5) && value <= 1) {
            c.split = value != 0;
        } else if (keyLength == 8 && !std::memcmp(word, "tlscache", 8) && value <= 1) {
            c.tlsCache = value != 0;
        } else if (keyLength == 9 && !std::memcmp(word, "jointmask", 9)) {
            c.jointMask = value;
        } else if (keyLength == 8 && !std::memcmp(word, "restdeco", 8)) {
            c.restDeco = value;
        } else if (keyLength == 7 && !std::memcmp(word, "pcensus", 7) && value <= 1) {
            c.profileCensus = value != 0;
        } else if (keyLength == 8 && !std::memcmp(word, "tobylist", 8)) {
            c.tobyList = value;
        } else if (keyLength == 10 && !std::memcmp(word, "namesearch", 10)) {
            c.nameSearch = value;
        } else if (keyLength == 9 && !std::memcmp(word, "slotboxes", 9)) {
            c.slotBoxes = value;
        } else if (keyLength == 6 && !std::memcmp(word, "bgwait", 6)) {
            c.bgWait = value;
        } else if (keyLength == 9 && !std::memcmp(word, "jointwalk", 9)) {
            c.jointWalk = value;
        } else if (keyLength == 10 && !std::memcmp(word, "drawvalues", 10)) {
            c.drawValues = value;
        } else if (keyLength == 11 && !std::memcmp(word, "actorlights", 11)) {
            c.actorLights = value;
        } else if (keyLength == 8 && !std::memcmp(word, "posework", 8)) {
            c.poseWork = value;
        } else if (keyLength == 11 && !std::memcmp(word, "hiddenmidna", 11)) {
            c.hiddenMidna = value;
        } else if (keyLength == 7 && !std::memcmp(word, "objrest", 7)) {
            c.objRest = value;
        } else if (keyLength == 10 && !std::memcmp(word, "nodrawtick", 10)) {
            c.noDrawTick = value;
        } else if (keyLength == 10 && !std::memcmp(word, "culljoints", 10)) {
            c.cullJoints = value;
        } else if (keyLength == 9 && !std::memcmp(word, "rodground", 9)) {
            c.rodGround = value;
        } else if (keyLength == 7 && !std::memcmp(word, "farrest", 7)) {
            c.farRest = value;
        } else {
            refused++;
        }
    }
    return refused;
}

// Read on the first call (game thread). No thread-safe static guard: the
// first call happens during boot, on the game thread, before any other
// thread runs game logic.
const Config& config();
#if defined(DUSK_GAME_DIAGNOSTICS)
// config().slotBoxes for the collision walks, which ask at every step,
// config().jointWalk for the walk over the joints, config().drawValues for the
// values of a native draw, config().actorLights for the lights of an actor and
// config().poseWork for the pose of a model.
extern unsigned char g_slotBoxes, g_jointWalk, g_drawValues, g_actorLights, g_poseWork;
#define DUSK_POSE_WORK (dNativeLogic::g_poseWork != dNativeLogic::Off)
#define DUSK_POSE_VERIFY (dNativeLogic::g_poseWork == dNativeLogic::Verify)
#else
#define DUSK_POSE_WORK true
#define DUSK_POSE_VERIFY false
#endif

// Counters of one census window (game thread only). Single adds count in every
// build, since a test would cost as much; tables, walks and clocks ask
// config().census first.
struct Census {
    unsigned ticks;
    unsigned searchById, searchByIdIndexed, searchByIdMissing;
    unsigned searchByJudge, actorListJudge, createListJudge;
    unsigned nodesVisited;
    unsigned verifyChecks, verifyMismatches;
    unsigned actorById, actorByIdIndexed, actorByName, actorByNameIndexed;
    unsigned actorNodesById, actorNodesByName, actorNodesOther, actorOther;
    unsigned actorVerifyChecks, actorVerifyMismatches;
    unsigned rndCalls;
    unsigned kclCalls[6], kclPrisms[6], kclTriPnt;  // line gnd wallSort wall roof spl
    unsigned ccCoPairs, ccCoArea, ccCoShape, ccAtTgPairs, ccAtTgArea, ccAtTgShape;
    unsigned j3dJoints;
    // With ccbox=1 ccCoArea counts only the pairs whose boxes touch.
    unsigned ccCoHits, ccPreSkipped, ccPreChecks, ccPreMismatches, ccBoxMismatches;
    // Objects registered at each collision walk, walks: line gnd wall roof spl, other (sphere, shadow, capture, column).
    unsigned bgScanned[6], bgWalks[6];
    unsigned bgChanges;
    unsigned crrEligible, crrHits, crrSkipped, crrChecks, crrMismatches;
    unsigned kytagTicks, kytagParticles, kytagChecks, kytagMismatches;
    // mistlane: particles taken, verify checks and mismatches.
    unsigned mistTaken, mistChecks, mistMismatches;
    // chainrest: chains of locked doors met by a tick, those at rest, verify checks and mismatches.
    unsigned chainTicks, chainRests, chainChecks, chainMismatches;
    // shoprest: groups of the fishing shop (lures, rods, each board) met by a tick, those at rest, verify checks and mismatches.
    unsigned shopGroups, shopRests, shopChecks, shopMismatches;
    // weeds: ticks of the shop's 60 weeds, links that asked the functions, verify checks and mismatches.
    unsigned weedTicks, weedLeans, weedChecks, weedMismatches;
    // lines: line materials whose points were read by their draw, the points, verify checks (materials) and mismatches.
    unsigned lineMaterials, linePoints, lineChecks, lineMismatches;
    // snowlane: flakes of the blowing snow met by a tick, those taken in runs, verify checks and mismatches.
    unsigned snowFlakes, snowTaken, snowChecks, snowMismatches;
    // snowdraw: flakes of the packet asked by a picture, their quads made into records, verify checks (flakes) and mismatches.
    unsigned flakesDrawn, flakeQuads, flakeChecks, flakeMismatches;
    // fishhook: fish that asked whether one is on a hook, those answered without asking the others, verify checks and mismatches.
    unsigned fishAsks, fishNone, fishChecks, fishMismatches;
    unsigned groupPairs, groupPassedOver, groupWrong;
    // doorevents: doors that asked for their events, those with kept answers, verify checks and mismatches.
    unsigned doorAsks, doorKept, doorChecks, doorMismatches;
    unsigned envelopeModels, envelopeEntries, envelopeProducts;
    unsigned envelopeChecks, envelopeMismatches;
    // features::farLogic: actors of a reviewed profile asked while culled, and
    // those that rested (f_op_actor.cpp).
    unsigned farCandidates, farRested;
    // features::crowdJoints (d/d_native_crowd.h): walker calcs made in the
    // execute, left to wait, made in the draw method, and poses kept at setAnm.
    unsigned crowdMade, crowdRested, crowdMadeInDraw, crowdPosesKept;
    // Its verify mode (logic.txt crowd=2): poses and draw-time matrices
    // compared, those that differed, eyePos estimates and their error.
    unsigned crowdChecks, crowdMismatches, crowdEyeChecks;
    // drawcalc: face calcs left out of the execute, made in the draw method,
    // and in verify mode the comparisons and those that differed.
    unsigned faceDeferred, faceMadeInDraw, faceChecks, faceMismatches;
    float crowdEyeErrorSum, crowdEyeErrorMax;
    // anmcache: loads answered from the ring, read the original way, kept,
    // and in verify mode the comparisons and those that differed.
    unsigned anmHits, anmReads, anmChecks, anmMismatches;
    // calcwait: calcs of models with CPU-written arrays, first after the
    // painter (no wait) and later ones (wait as before); verify checks.
    unsigned calcFirst, calcAgain, calcChecks, calcMismatches;
    // rdjoints: partial calcs, whole calcs on undrawn ticks, poses kept at a
    // blend start, whole calcs owed to a draw, and the verify checks.
    unsigned rdPartial, rdWhole, rdPoseKept, rdCatchUp;
    unsigned rdChecks, rdMismatches, rdPoseChecks, rdPoseMismatches, rdCatchChecks, rdCatchMismatches;
    // jointmask: morph calcs on undrawn ticks asked, refused by reason
    // (rule off, blend or no animation, callbacks or CPU arrays, joints over 64
    // or no slot, event, banned or no gain), learning calcs, partial calcs
    // served, verify calcs, joints made and left out by the partial calcs,
    // whole calcs owed (read of a joint left out, draw, blend start), records
    // lost, and the verify counts.
    unsigned jmAsked, jmOff, jmBlend, jmShape, jmSize, jmEvent, jmBanned, jmLearn, jmServed, jmVerify;
    unsigned jmJointsMade, jmJointsLeft, jmLateRead, jmCatchDraw, jmPoseKept, jmLost;
    unsigned jmChecks, jmMismatches, jmReadMismatches, jmCatchChecks, jmCatchMismatches;
    // restdeco: mane updates of shadow beasts not drawn, and rested; verify
    // checks and mismatches (restdeco=2).
    unsigned decoCandidates, decoRested, decoChecks, decoMismatches;
    // Timed pictures (pcensus or profiled) in this census window.
    unsigned timedPictures;
    // tobylist: lists made, searches served from them (and walked as the
    // original because the list was full), verify checks and mismatches.
    unsigned tobyLists, tobyServed, tobyFull, tobyChecks, tobyMismatches;
    // namesearch: searches by name, lists made for them, verify checks and
    // mismatches.
    unsigned searchNamed, namedLists, namedChecks, namedMismatches;
    // slotboxes: objects the collision walks stopped at, verify checks and
    // mismatches.
    unsigned bgMet, boxChecks, boxMismatches;
    // actorlights: calls for an actor's lights, those of the same actor as the
    // call before (diagnostics builds), those a kept answer serves, verify checks
    // and mismatches.
    unsigned lightCalls, lightsAgain, lightsGiven, lightChecks, lightMismatches;
    // posework (diagnostics builds): joints sampled the short way and the
    // former one, quaternions made for a blend, verify checks and mismatches.
    unsigned poseShort, poseFormer, poseQuats, poseChecks, poseMismatches;
    // hiddenmidna: ticks nothing showed her, and draws that found her parts
    // unplaced (0 expected).
    unsigned midnaHidden, midnaParts;
    // objrest: ticks of pots, boxes, barrels and skulls, those left out, verify
    // checks and mismatches.
    unsigned objTicks, objRests, objChecks, objMismatches;
    // nodrawtick: passes on undrawn ticks, actors tested, the condition
    // set or cleared by the test (in mode 2: that would be), one-tick
    // statuses cleared.
    unsigned noDrawPasses, noDrawActors, noDrawSet, noDrawCleared, noDrawStatus;
    // culljoints: morph calcs of reviewed actors not drawn in the last picture
    // on drawing ticks (also counted in jm*): asked, served partial, learning,
    // verify calcs, whole calcs owed to a draw or a read of a joint left out,
    // and old records made whole before reuse.
    unsigned cjAsked, cjServed, cjLearn, cjVerify, cjCatchDraw, cjCatchRead, cjOld;
    // rodground: ground queries of the fishing line asked, answered from the
    // tick before, line passes whose kept answers the world change dropped,
    // verify checks and mismatches.
    unsigned rodPoints, rodServed, rodWorld, rodChecks, rodMismatches;
    // farrest: executes of reviewed profiles asked while not drawn, those the
    // rule allows to rest, and those that rested (farrest=1).
    unsigned farRestAsked, farRestWould, farRestRested;
};
extern Census census;

// Actor-list walks by any other judge, by judge function (census line); the
// time is 0 on pictures that are not timed.
void countOtherJudge(void* judge, unsigned nodes, unsigned long long ticks = 0);

// A census line of any length: OSReport keeps 255 bytes of a line
// (platforms/3ds/runtime/bootstrap.cpp), so a long line goes out in pieces cut
// at spaces, the later ones headed "Native logic (cont.):".
void reportLine(const char* text);

// Measurement aid (census=1): logic time of a tagged piece of code by (tag,
// id), summed over the census window; the largest print with the census
// ("Native logic hot"). Tags are string literals. The clock is the system
// tick (game thread).
unsigned long long hotClock();
void noteHot(const char* tag, int id, unsigned long long ticks);
// The two ends of a noteHot: without the census neither reads the clock (a
// system call, 258 ns).
inline unsigned long long hotStart() { return config().census ? hotClock() : 0; }
inline void hotEnd(const char* tag, int id, unsigned long long start) {
    if (start != 0) noteHot(tag, id, hotClock() - start);
}

// Called once per drawn picture from the process manager; prints the census
// every 300 drawn pictures when census=1.
void endPicture();

// Package logic: timing of the logic by section and by process
// profile, on the timed pictures (pcensus=1: every picture; else the profiled
// ones). Game thread only.
enum Section {
    secParticle3D,  // dPa_control_c::calc3D in the play scene's draw logic
    secParticle2D,  // dPa_control_c::calc2D
    secBgMove,      // dBgS::Move (moving backgrounds)
    secCcMove,      // dCcS::Move (the collider pass)
    secAudio,       // mDoAud_Execute (the game side of the sound)
    secAudioLock,   // time the game thread waited for the audio lock in it
    secProcSearch,  // fpcEx_Search (every process, by a judge function)
    secActorSearch, // fopAcIt_Judge by a judge other than id and name
    secCalc,        // J3DModel::calc and partial calcs
    secCount
};
extern bool g_timing;     // this picture is timed
extern bool g_tickDraws;  // the logic tick running enters the draw lists
// The process whose execute runs (fpcEx_Execute; NULL outside).
extern void* g_execProcess;
struct SectionTimes {
    unsigned long long ticks[2][secCount];
    unsigned calls[2][secCount];
    unsigned timedTicks[2];
};
extern SectionTimes sections;
unsigned long long hotClock();
struct SectionScope {
    int section;
    unsigned long long start;
    explicit SectionScope(int s) : section(g_timing ? s : -1), start(0) {
        if (section >= 0) start = hotClock();
    }
    ~SectionScope() {
        if (section >= 0) {
            sections.ticks[g_tickDraws][section] += hotClock() - start;
            sections.calls[g_tickDraws][section]++;
        }
    }
};
// Start of a logic tick's execute phase (f_pc_manager.cpp).
void beginTick(bool draws, bool profiled);
// A timed process execute (fpcEx_Execute) and a timed joint calc.
int timedExecute(void* process);
void noteCalc(unsigned long long ticks);
// An actor executed while it was not drawn (culled), by profile.
void noteCulledExecute(int prof, unsigned long long ticks);
// Judge searches by judge function: calls, nodes walked, time (timed only).
void countProcessJudge(void* judge, void* caller, unsigned nodes, unsigned long long ticks);
// The automatic test's in-run A/B (dev_console.cpp ab=logic:NAME): the rule
// NAME of logic.txt (a key of parseConfig; math names three) set to its
// value at the session's start (flipped false) or the opposite (true: on or
// verify becomes off, off becomes on). Game thread, between two pictures.
// False for a name that is no rule.
bool switchRule(const char* name, bool flipped);

}  // namespace dNativeLogic

#endif /* D_NATIVE_LOGIC_H */
