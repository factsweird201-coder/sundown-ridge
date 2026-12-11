// Talking to people, the frontier way. Everyone in town has a temperament, a name and a job, and
// what they say is put together on the spot from who they are, the hour, the weather, where they live,
// and what they know about you (your bounty, the blood on you, the whiskey on your breath).
//
// Walk up to someone and look at them:
//   G  greet (again: chat, and they'll pass on what they've heard, which marks your map)
//   X  antagonize (keep at it and a hothead draws on you, a nervous one runs)
//   G  defuse, once they're riled
// Aim at an unarmed townsperson to hold them up; they put their hands up and Z robs them.
// A robbery is a crime like any other: only a crime if somebody sees it (Law.cpp).
#include "Game.h"
#include "Interiors.h"

namespace {
u32 Parch(float a = 1) { return RGBA(0.94f, 0.86f, 0.72f, a); }
u32 Gold(float a = 1) { return RGBA(0.93f, 0.72f, 0.33f, a); }
Input& Inp() { return g_platform.in; }

enum Mood { M_FRIENDLY, M_GRUFF, M_NERVOUS, M_CHATTY, M_DRUNK, M_PIOUS, M_COUNT };
enum LineKind { L_PASSBY, L_GREET, L_CHAT, L_ANTAG1, L_ANTAG2, L_FIGHT, L_FLEE, L_DEFUSE, L_HANDSUP, L_ROBBED, L_AGAIN, L_LAW_WARN };

const char* kFirst[] = {"Abe", "Clem", "Ezra", "Hollis", "Jeb", "Amos", "Wyatt", "Silas", "Otis", "Rufus", "Elias", "Virgil", "Hank", "Cyrus", "Tom",
                        "Luther", "Morgan", "Josiah", "Earl", "Walt", "Gus", "Ned", "Percy", "Ike", "Jasper", "Royce", "Dutch", "Floyd", "Homer", "Lyle"};
const char* kLast[] = {"Pruitt", "Calhoun", "Brannigan", "Tate", "Holloway", "McCready", "Doyle", "Sutter", "Bixby", "Crane", "Whitaker", "Gentry",
                       "Hobbs", "Larkin", "Duffy", "Oakes", "Pickett", "Rourke", "Spratt", "Yates"};

std::string Pick(std::initializer_list<std::string> l) {
    int i = g_rng.Int(0, (int)l.size() - 1);
    return *(l.begin() + i);
}
std::string Dir8(const Vec3& from, const Vec3& to) {
    static const char* names[] = {"north", "northeast", "east", "southeast", "south", "southwest", "west", "northwest"};
    float a = atan2f(to.x - from.x, to.z - from.z);
    int k = ((int)floorf(a / (PI / 4) + 0.5f) % 8 + 8) % 8;
    return names[k];
}
std::string Miles(float m) {
    float mi = m / 1609.0f;
    if (mi < 0.35f) return "a short ride";
    if (mi < 0.8f) return "half a mile or so";
    if (mi < 1.4f) return "about a mile";
    return Format("a good %d miles", (int)(mi + 0.5f));
}
bool TownsFolk(const Npc& n) { return (n.role == ROLE_TOWN || n.role == ROLE_SHERIFF) && !n.story && n.state != NS_DEAD && !(n.enc && !n.encDone); }
}

void Game::InitNpcPersona(Npc& n, Rng& r) {
    n.persona = r.Int(0, 0x7FFFFFFF);
    if (n.job == 2) n.mood = r.Chance(0.6f) ? M_DRUNK : M_GRUFF;                 // saloon regulars
    else if (n.job == 7 || n.job == 9) n.mood = M_PIOUS;
    else if (n.role == ROLE_SHERIFF) n.mood = r.Chance(0.5f) ? M_GRUFF : M_FRIENDLY;
    else {
        float x = r.F();
        n.mood = x < 0.3f ? M_FRIENDLY : x < 0.5f ? M_GRUFF : x < 0.66f ? M_NERVOUS : x < 0.86f ? M_CHATTY : x < 0.94f ? M_DRUNK : M_PIOUS;
    }
    n.given = std::string(kFirst[r.Int(0, (int)(sizeof kFirst / sizeof *kFirst) - 1)]) + " " + kLast[r.Int(0, (int)(sizeof kLast / sizeof *kLast) - 1)];
    n.armed = n.role == ROLE_SHERIFF || r.Chance(n.mood == M_GRUFF || n.mood == M_DRUNK ? 0.6f : 0.25f);
}

// ------------------------------------------------------------------ what they say
std::string Game::NpcLine(Npc& n, int kind) {
    const float tod = env.timeOfDay;
    const bool morning = tod >= 5 && tod < 11.5f, evening = tod >= 17.5f && tod < 21.5f, night = tod >= 21.5f || tod < 5;
    const bool rain = env.rain > 0.3f;
    const bool known = lawBounty > 0 || lawState == LAW_WANTED;
    const bool bloody = combatT < 40;
    const bool drunkP = pl.drunk > 0.25f;
    const bool hurt = pl.health < 35;
    const int t = n.town >= 0 ? n.town : g_world.NearestTown(n.pose.pos);
    const Town& T = g_world.towns[t];
    const int mood = n.mood;
    std::string s;
    auto hello = [&]() -> std::string {
        if (night) return Pick({"Late to be wanderin'.", "Evenin'. Or mornin', I lose track.", "Can't sleep either, huh?"});
        if (morning) return mood == M_GRUFF ? Pick({"Mornin'.", "Hmph. Mornin'."}) : Pick({"Mornin'!", "Good mornin' to ya.", "Early start, stranger?"});
        if (evening) return Pick({"Evenin'.", "Evenin', stranger.", "Fine evenin', ain't it?"});
        return Pick({"Afternoon.", "Howdy.", "Day to ya.", "Hello there."});
    };
    switch (kind) {
    case L_PASSBY:
    case L_GREET: {
        // what they notice about you comes first
        if (known && g_rng.Chance(0.6f)) return mood == M_NERVOUS ? Pick({"Y-you're the one on the poster...", "Please, I don't want no trouble."})
                                                                   : Pick({"Ain't you the one on that poster?", "Sheriff'd like a word with you, I reckon.", "Seen your face on the board. Ugly likeness."});
        if (bloody && g_rng.Chance(0.6f)) return Pick({"Lord, is that blood on you?", "You been in a scrap, mister?", "Whatever you did, keep it outside.", "You look like you crawled out of a gunfight."});
        if (drunkP && g_rng.Chance(0.6f)) return Pick({"You smell like a distillery.", "Somebody's had a few.", "Walk straight, friend. Or try to."});
        if (hurt && g_rng.Chance(0.5f)) return Pick({"You look half dead.", "Doc's in town, if you need patchin'.", "Sit down before you fall down."});
        if (rain && g_rng.Chance(0.4f)) return Pick({"Hell of a downpour.", "Rain's good for the grass, bad for my knees.", "Wet enough for ya?"});
        if (n.met > 0 && g_rng.Chance(0.5f)) return Pick({"You again.", "Back already?", "Well, if it ain't my new friend.", "We keep runnin' into each other."});
        switch (n.job) {   // their trade
        case 0: return Pick({"Help you find somethin'?", "Cash only, friend.", "Fresh stock came in on the wagon.", "Browse all you like. Steal and I'll know."});
        case 1: return Pick({"What'll it be?", "Whiskey's two bits. Don't start nothin'.", "Bar's open.", "You look like you could use a drink."});
        case 3: return Pick({"Need a room? Clean sheets.", "Sign the ledger, if you please.", "Bath's extra.", "Quiet hours after ten."});
        case 4: return Pick({"Your money's safe with us.", "Next, please.", "Deposits on the left.", "Mind the line."});
        case 5: return Pick({"Keep your iron holstered in town.", "Sheriff's out back. What d'you need?", "Behave yourself and we'll get along."});
        case 7: return Pick({"All are welcome in the Lord's house.", "Bless you, child.", "Service is Sunday, sunup."});
        case 8: return Pick({"Mind the mare, she kicks.", "Hay don't stack itself.", "Boss is up at the house."});
        case 9: return Pick({"Shh. The Reverend's speakin'.", "Bless you, stranger.", "Pray for rain, friend."});
        default: break;
        }
        switch (mood) {
        case M_FRIENDLY: s = hello() + " " + Pick({"Welcome to " + T.name + ".", "Nice to see a new face.", "Fine day for it.", "", "Stay a while."}); break;
        case M_GRUFF: s = Pick({"What.", "Move along.", "Don't block the walk.", "Hmph.", "Yeah, yeah. Howdy.", "You lost?"}); break;
        case M_NERVOUS: s = Pick({"Oh! You startled me.", "H-hello.", "Didn't see you there.", "Mornin'... or... yes. Hello."}); break;
        case M_CHATTY: s = hello() + " " + Pick({"You new in " + T.name + "?", "Ain't seen you before. Where you from?", "Heard the news? No? Well...", "Lovely weather. Well, it was."}); break;
        case M_DRUNK: s = Pick({"*hic* Evenin'... whatever time it is.", "You're my best friend, you know that?", "Buy me a drink and I'll tell you a secret.", "Who moved the street?"}); break;
        case M_PIOUS: s = Pick({"God bless you.", "Peace be with you.", "Have you been to church lately?", "The Lord sees all, stranger."}); break;
        }
        return s;
    }
    case L_AGAIN:
        return Pick({"Somethin' else?", "Still here?", "What now?", "Yes?"});
    case L_ANTAG1:
        if (n.role == ROLE_SHERIFF) return Pick({"Careful now.", "Watch your mouth around the badge.", "You lookin' for a night in the cell?"});
        switch (mood) {
        case M_GRUFF: return Pick({"Say that again, I dare ya.", "Watch it, pal.", "You wanna dance?"});
        case M_NERVOUS: return Pick({"I-I don't want trouble.", "Please, leave me be.", "W-what did I do?"});
        case M_DRUNK: return Pick({"Hey! I'm drunk, not deaf!", "You talkin' to me? *hic*", "Them's fightin' words... I think."});
        case M_PIOUS: return Pick({"I'll pray for you.", "Such anger, friend.", "Turn the other cheek, they say."});
        default: return Pick({"Excuse me?", "Well, that's rude.", "No need for that.", "What's your problem?"});
        }
    case L_ANTAG2:
        if (n.role == ROLE_SHERIFF) return Pick({"Last warnin'.", "One more word and you're in irons.", "Keep pushin', see what happens."});
        if (mood == M_NERVOUS) return Pick({"Somebody help!", "Leave me alone!", "I'm callin' the sheriff!"});
        return Pick({"Back off.", "You're pushin' your luck.", "I'm warnin' you.", "Keep it up and see what happens."});
    case L_FIGHT: return Pick({"That's it!", "You asked for it!", "Draw, you son of a gun!", "Let's settle this!"});
    case L_FLEE: return Pick({"Help! Help!", "Get away from me!", "Somebody fetch the sheriff!", "Crazy fool!"});
    case L_DEFUSE: return n.annoy > 1.5f ? Pick({"...Fine. Just get outta my sight.", "Don't let it happen again.", "Hmph. Alright."}) : Pick({"No harm done.", "Alright, alright.", "Forget it."});
    case L_HANDSUP: return Pick({"Don't shoot! Don't shoot!", "Easy, easy!", "Take what you want!", "Please, I got kids!", "Alright! Alright!"});
    case L_ROBBED: return Pick({"Thief! Thief!", "Robbery! Somebody help!", "He robbed me!", "Sheriff! SHERIFF!"});
    case L_LAW_WARN: return "That's it. You're under arrest!";
    case L_CHAT: {
        // gossip, or something useful: the first thing on this list that you don't know yet
        Vec3 here = n.pose.pos;
        std::vector<std::string> tips;
        int campI = -1; float campD = 1e9f;
        for (size_t c = 0; c < camps.size(); c++) {
            if (camps[c].cleared || camps[c].discovered) continue;
            float d = DistanceXZ(here, g_world.places[camps[c].place].pos);
            if (d < campD) { campD = d; campI = (int)c; }
        }
        int townI = -1; float townD = 1e9f;
        for (size_t k = 0; k < g_world.places.size(); k++) {
            const Place& pc = g_world.places[k];
            if (pc.type != 0 || pc.discovered || (int)k == 0) continue;
            float d = DistanceXZ(here, pc.pos);
            if (d < townD && d > 200) { townD = d; townI = (int)k; }
        }
        int vistaI = -1; float vistaD = 1e9f;
        for (size_t k = 0; k < g_world.places.size(); k++) {
            const Place& pc = g_world.places[k];
            if (pc.type != 2 || pc.discovered) continue;
            float d = DistanceXZ(here, pc.pos);
            if (d < vistaD) { vistaD = d; vistaI = (int)k; }
        }
        float r = g_rng.F();
        if (campI >= 0 && r < 0.4f) {
            const Place& pc = g_world.places[camps[campI].place];
            camps[campI].discovered = true;
            Notify("Map updated", pc.name + " is marked on your map.", 3);
            return Pick({"Word is there's a gang holed up at ", "Folks say outlaws camp out at ", "Stay clear of "}) + pc.name + ", " + Miles(campD) + " " + Dir8(here, pc.pos) + ".";
        }
        if (townI >= 0 && r < 0.65f) {
            Place& pc = g_world.places[townI];
            pc.discovered = true;
            Notify("Map updated", pc.name + " is marked on your map.", 3);
            return pc.name + Pick({" lies ", " is ", " sits "}) + Miles(townD) + " " + Dir8(here, pc.pos) + Pick({". Got its own sheriff and a saloon.", ". Quieter than here, mostly.", ". Follow the road, you can't miss it."});
        }
        if (vistaI >= 0 && r < 0.8f) {
            const Place& pc = g_world.places[vistaI];
            return Pick({"Ride up to ", "If you ever get to ", "My pa used to take me to "}) + pc.name + ", " + Dir8(here, pc.pos) + Pick({". Best view in the territory.", ". You can see clear to the mountains.", ". Worth the climb."});
        }
        if (activeBounty < 0 && !bounties.empty() && r < 0.9f) {
            for (const Bounty& b : bounties)
                if (b.status == 0) return "Sheriff's posted paper on " + b.name + ". " + Pick({"Reward's good.", "Mean one, that.", "Board's by the sheriff's office."});
        }
        // gossip, by town
        switch (T.theme) {
        case 1: return Pick({"Copper seam's runnin' thin. Half the miners'll be gone by spring.", "Assay office pays fair, if you find color.", "Dust gets in everything out here. Everything.", "Rattlers come out after dark. Watch your step.",
                             "Hoist cable parted last month. Cage dropped two hundred feet. Empty, thank God.", "Ore wagons go out Tuesdays. That's when the road agents come callin'."});
        case 2: return Pick({"Snow comes early up here. Lay in supplies.", "Elk come down the pass come autumn. Good huntin'.", "Timber company's buyin' every tree on the ridge.", "Wolves been at the Pruitt herd again.",
                             "Mill whistle blows at six. You'll hear it in your sleep.", "Lost two fingers to that saw. Still the best job in town."});
        case 3: return Pick({"River's up. Ford's tricky after rain.", "Best catfish in the territory, right off the bank.", "The Paddlewheel waters its whiskey. Don't tell 'em I said so.", "Ferry man drowned last spring. Nobody's took the job.",
                             "Elevator's full to the roof. Good year for wheat.", "Grain buyer's from back East. Pays in paper, so count it twice."});
        case 4: return Pick({"Silver's up the hill. So's the cold.", "Pass closes with the first big snow. Then it's just us.", "Don't drink the snowmelt by the tailings. Tastes of the mine.",
                             "Saw a cougar on the cabin roof Tuesday. Just sittin' there.", "Summit House keeps a fire all night. Best seat's by the stove."});
        case 5: return Pick({"Springs are bitter, but they never run dry. That's why we're here.", "Padre rings the bells at sundown. Set your watch by him.", "Cantina's cool in the afternoon. Thick walls.",
                             "Mind the plaza at noon. Sun'll cook you.", "Trading post takes hides, silver, or a good story.", "Old Mendez says rain by Sunday. Old Mendez says that every week."});
        case 0: if (T.street > 10) return Pick({"Drive's comin' up from Texas next week. Town'll be loud.", "Stockyard's full. Smell it from here, can't you?", "Cattle money built that bank. Cattle money'll rob it, too.",
                                                "Price of beef's down again.", "Church bell's from St. Louis. Come up the river and over by wagon."});
                [[fallthrough]];
        default: return Pick({"Railroad's comin' through, they say. Any year now.", "Sheriff Cole's a fair man. Mostly.", "The Lucky Spur had a shootin' last week. Over cards, naturally.", "Stagecoach got hit on the north road. Third time this year.",
                              "Price of beef's down again.", "Doc drinks. Don't let him near you after noon."});
        }
    }
    }
    return hello();
}

// ------------------------------------------------------------------ interaction
void Game::PlayerSays(const std::string& s) { plSay = s; plSayT = 3.2f; }

void Game::NpcSay(Npc& n, const std::string& s, float delay) {
    if (delay > 0) { n.reply = s; n.replyT = delay; return; }
    n.say = s; n.sayT = std::max(2.8f, 1.2f + s.size() * 0.055f);
}

void Game::UpdateTalk(float dt) {
    plSayT = std::max(0.0f, plSayT - dt);
    for (auto& n : npcs) {
        if (n.replyT > 0) { n.replyT -= dt; if (n.replyT <= 0 && n.state != NS_DEAD) NpcSay(n, n.reply); }
        n.annoy = std::max(0.0f, n.annoy - dt * 0.02f);
        if (n.handsUp > 0 && n.state != NS_DEAD) {
            n.handsUpT -= dt;
            if (n.handsUpT <= 0) { n.handsUp = 0; if (n.role == ROLE_TOWN) { n.state = NS_FLEE; n.timer = 12; } }
        }
        n.pose.handsUp = Approach(n.pose.handsUp, n.handsUp > 0 && n.state != NS_DEAD ? 1.0f : 0.0f, 5, dt);
    }
    talkNpc = -1; holdupNpc = -1; talkPrompt.clear();
    if (state != GS_PLAY || pl.mounted || dialogT > 0 || screen != SCR_NONE || vistaPlace >= 0) return;
    Input& in = Inp();

    // aiming at an unarmed townsperson: hold-up
    if (pl.aiming && pl.weapon > 0) {
        float best = 0.975f;
        for (size_t i = 0; i < npcs.size(); i++) {
            Npc& n = npcs[i];
            if (!TownsFolk(n) || n.role == ROLE_SHERIFF || n.robbed) continue;
            Vec3 c = n.pose.pos + Vec3(0, n.pose.sitting ? 1.0f : 1.3f, 0);
            Vec3 to = c - cam.pos; float d = Length(to);
            if (d > 14 || d < 0.5f) continue;
            float dot = Dot(to / d, cam.fwd);
            if (dot > best) { best = dot; holdupNpc = (int)i; }
        }
        if (holdupNpc >= 0) {
            Npc& n = npcs[holdupNpc];
            if (n.handsUp <= 0) {
                n.handsUp = 1; n.handsUpT = 6; n.sitting = false; n.vel = Vec3();
                if (n.state == NS_FLEE) n.state = NS_IDLE;
                NpcSay(n, NpcLine(n, L_HANDSUP));
            }
            n.handsUpT = std::max(n.handsUpT, 2.0f);
            talkPrompt = "[Z] Rob " + (n.met > 0 ? n.given : std::string("them"));
            if (in.Pressed('Z')) {
                int cash = n.job == 0 || n.job == 1 || n.job == 3 ? g_rng.Int(20, 45) : n.job == 4 ? g_rng.Int(40, 90) : g_rng.Int(2, 18);
                pl.money += cash; n.robbed = true; n.handsUpT = 1.2f;
                g_audio.Play(SFX_CASH, 0.6f);
                PlayerSays(Pick({"Hand it over. Slow.", "Your money. Now.", "Empty your pockets.", "The cash box. Move."}));
                Notify("Robbery", Format("Took $%d.", cash), 3);
                NpcSay(n, NpcLine(n, L_ROBBED), 1.6f);
                CrimeRobbery(n);
            }
            return;
        }
    }

    // looking at someone close by: talk
    Vec3 eye = PlayerHead();
    float bestS = 1e9f;
    for (size_t i = 0; i < npcs.size(); i++) {
        const Npc& n = npcs[i];
        if (!TownsFolk(n) || n.state == NS_FLEE || n.witness) continue;
        Vec3 to = n.pose.pos + Vec3(0, 1.2f, 0) - eye; to.y *= 0.4f;
        float d = Length(to);
        if (d > 4.2f) continue;
        Vec3 f = Normalize(Vec3(cam.fwd.x, 0, cam.fwd.z));
        float dot = Dot(Normalize(Vec3(to.x, 0, to.z)), f);
        if (dot < 0.55f) continue;
        float score = d * (2.0f - dot);
        if (score < bestS) { bestS = score; talkNpc = (int)i; }
    }
    if (talkNpc < 0) return;
    Npc& n = npcs[talkNpc];
    const bool riled = n.annoy >= 0.75f;
    std::string name = n.met > 0 ? n.given : (n.name.empty() ? "" : n.name);
    std::string g = riled ? "[G] Defuse" : (n.met > 0 && n.talkT > 0 ? "[G] Chat" : "[G] Greet");
    talkPrompt = (name.empty() ? "" : name + "    ") + g + "    [X] Antagonize";
    n.talkT = std::max(0.0f, n.talkT - dt);
    if (n.replyT > 0) return;   // let them answer first
    if (in.Pressed('G')) {
        if (riled) {
            PlayerSays(Pick({"Easy now. I don't want trouble.", "Forget I said anything.", "My mistake, friend.", "Let's both calm down."}));
            NpcSay(n, NpcLine(n, L_DEFUSE), 1.0f);
            n.annoy = std::max(0.0f, n.annoy - 1.6f);
        } else if (n.met > 0 && n.talkT > 0) {
            PlayerSays(Pick({"What's the news around here?", "Anything worth knowin'?", "Heard anything interestin'?", "What's there to do around here?"}));
            NpcSay(n, NpcLine(n, L_CHAT), 1.1f);
            n.talkT = 12;
        } else {
            bool night = env.timeOfDay >= 21.5f || env.timeOfDay < 5;
            PlayerSays(night ? Pick({"Evenin'.", "Quiet night.", "Howdy."}) : Pick({"Howdy.", "Afternoon.", "How do.", "Mornin'.", "Hello there."}));
            std::string line = NpcLine(n, L_GREET);
            if (n.met == 0 && g_rng.Chance(0.5f) && n.mood != M_GRUFF && n.mood != M_NERVOUS) line += " Name's " + n.given.substr(0, n.given.find(' ')) + ".";
            NpcSay(n, line, 1.0f);
            n.met++; n.talkT = 12; n.waveT = 25;
        }
    } else if (in.Pressed('X')) {
        n.annoy = floorf(n.annoy + 0.5f) + 1.0f;
        const float lvl = n.annoy;
        PlayerSays(Pick({"You got a problem?", "Nice hat. Shame about the face.", "Get outta my way.", "What're you lookin' at?", "You smell worse than my horse.",
                         "Your mother dresses you?", "Move it, old timer.", "I don't like your face."}));
        if (n.role == ROLE_SHERIFF) {
            if (lvl >= 3) { NpcSay(n, NpcLine(n, L_LAW_WARN), 0.8f); n.annoy = 0; StartWanted("Harassing a lawman"); }
            else NpcSay(n, NpcLine(n, lvl >= 2 ? L_ANTAG2 : L_ANTAG1), 0.9f);
        } else if (lvl >= 3 || (lvl >= 2 && (n.mood == M_GRUFF || n.mood == M_DRUNK) && g_rng.Chance(0.5f))) {
            if (n.armed && n.mood != M_NERVOUS && n.mood != M_PIOUS) {
                // a hothead draws: from here it's a gunfight, and shooting back isn't murder
                NpcSay(n, NpcLine(n, L_FIGHT));
                n.role = ROLE_OUTLAW; n.camp = -1; n.staff = false; n.sitting = false; n.pose.sitting = false;
                n.state = NS_COMBAT; n.ammo = 6; n.accuracy = 0.22f; n.fireCd = 1.2f; n.seesPlayer = true;
                n.name = n.given;
                Notify("Duel", n.given + " drew on you. Defending yourself is no crime.", 3);
            } else {
                NpcSay(n, NpcLine(n, L_FLEE));
                n.state = NS_FLEE; n.timer = 12; n.sitting = false;
            }
        } else if (lvl >= 2 && n.mood == M_NERVOUS) {
            NpcSay(n, NpcLine(n, L_FLEE), 0.6f);
            n.state = NS_FLEE; n.timer = 10; n.sitting = false;
        } else NpcSay(n, NpcLine(n, lvl >= 2 ? L_ANTAG2 : L_ANTAG1), 0.9f);
    }
}

void Game::DrawTalkHud() {
    Ui& u = g_ui;
    if (!talkPrompt.empty() && prompt.empty()) {
        float py = u.h - u.S(150), pw = u.TextWidth(talkPrompt, u.S(24)) + u.S(36);
        u.Rect(u.w / 2 - pw / 2, py - u.S(8), pw, u.S(40), RGBA(0, 0, 0, 0.35f));
        u.Text(talkPrompt, u.w / 2, py, u.S(24), Parch(), ALIGN_CENTER);
    } else if (!talkPrompt.empty()) u.Text(talkPrompt, u.w / 2, u.h - u.S(150) + u.S(44), u.S(22), Parch(0.75f), ALIGN_CENTER);
    if (plSayT <= 0 || plSay.empty()) return;
    float al = Saturate(plSayT * 2);
    float y = u.h - u.S(205);
    float w = u.TextWidth(plSay, u.S(26)) + u.S(40);
    u.Rect(u.w / 2 - w / 2, y - u.S(8), w, u.S(42), RGBA(0, 0, 0, 0.35f * al));
    u.Text("You", u.w / 2 - w / 2 + u.S(4), y - u.S(30), u.S(18), Gold(al), ALIGN_LEFT);
    u.Text(plSay, u.w / 2, y, u.S(26), Parch(al), ALIGN_CENTER);
}
