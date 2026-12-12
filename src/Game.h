// Sundown Ridge gameplay: player on foot and horseback, gunplay, outlaw camps,
// bounties, wildlife, town services, vistas, photo mode, save/load.
#pragma once
#include "Characters.h"
#include "Audio.h"
#include "World.h"
#include "Platform.h"
#include "Ui.h"

enum GameState { GS_LOADING, GS_TITLE, GS_PLAY, GS_PHOTO, GS_DEAD };
enum Screen { SCR_NONE, SCR_PAUSE, SCR_SETTINGS, SCR_CONTROLS, SCR_MAP, SCR_SHOP, SCR_TITLE_MENU };
enum ShopKind { SHOP_STORE, SHOP_SALOON, SHOP_HOTEL, SHOP_BOARD, SHOP_STABLE };

enum NpcRole { ROLE_OUTLAW, ROLE_LEADER, ROLE_TOWN, ROLE_SHERIFF, ROLE_LAWMAN };
enum NpcState { NS_IDLE, NS_WANDER, NS_ALERT, NS_COMBAT, NS_FLEE, NS_DEAD };

struct Npc {
    NpcRole role = ROLE_OUTLAW;
    NpcState state = NS_IDLE;
    HumanPose pose;
    Outfit outfit;
    Vec3 vel, target, home;
    float hp = 100, maxHp = 100, timer = 0, fireCd = 2, flash = 0, deadTime = 0;
    float accuracy = 0.35f, reloadT = 0, losTimer = 0, sayT = 0, waveT = 0, prevYaw = 0;
    int camp = -1, ammo = 6, bounty = -1;
    bool looted = false, seesPlayer = false, sitting = false, talking = false;
    bool staff = false, postSit = false;   // works inside a building: stays at its post (home), facing homeYaw, seated if postSit
    float homeYaw = 0;
    bool witness = false;    // saw a crime and is running to tell the law (Law.cpp)
    bool hasHorse = false, mounted = false;   // lawmen ride in, then fight on foot beside the horse
    QuadPose horsePose; HorseLook horseLook;
    float lostT = 0;         // lawman: time since the player was last seen
    int story = 0;   // story character id (Story.cpp), 0 = none
    bool scripted = false;   // a cutscene actor: the scene sets its pose every frame
    // conversation (Talk.cpp)
    int town = -1, job = -1, mood = 0, persona = 0, met = 0;   // home town, staff job (Interiors.h), temperament, times greeted
    float annoy = 0, replyT = 0, talkT = 0, handsUp = 0, handsUpT = 0;
    bool armed = false, robbed = false;
    std::string given, reply;   // their own name (told once you've met), a line waiting to be said
    // roadside encounters, bounty hunters, chatting with each other (Encounters.cpp)
    int enc = 0, encKind = 0; bool encDone = false, hunter = false; float encT = 0;
    float chatT = 0, chatTurn = 0; int chatLines = 0; Vec3 chatAt;
    std::string name, say;
    std::vector<HitSphere> hits;
};

enum AnimalState { AS_GRAZE, AS_WALK, AS_FLEE, AS_STALK, AS_CHARGE, AS_DEAD };

struct Animal {
    Species sp = SP_DEER;
    QuadPose pose;
    HorseLook look;
    AnimalState state = AS_GRAZE;
    float hp = 60, timer = 0, flash = 0, deadTime = 0, speedWant = 0, biteCd = 0, soundT = 5;
    Vec3 target;
    bool antlers = false, skinned = false;
    bool scripted = false;   // posed by a cutscene or the story (no AI)
    int herd = 0;
    // wolves keep to a home range: they hunt from it, give up a chase that runs too long or too far, and sulk a while after
    Vec3 home; bool hasHome = false;
    float chaseT = 0, calmT = 0;
    std::vector<HitSphere> hits;
};

struct Bird {
    Vec3 center, pos, dir;
    float radius = 40, angle = 0, speed = 12, flap = 0, size = 1, bob = 0;
    Vec3 color{0.2f, 0.15f, 0.1f};
    bool eagle = false;
};

struct Particle {
    Vec3 pos, vel;
    float life = 0, maxLife = 1, size = 0.2f, grow = 0, drag = 0, gravity = 0, seed = 0;
    Vec4 color;
    int type = 0;
    bool additive = true;
    Vec3 stretch; float stretchLen = 0;
};

struct TempLight { Vec3 pos; float radius = 8, life = 0.08f; Vec3 color; };

struct Note { std::string title, text; float t = 0, dur = 5; };

struct Camp { int place = -1; bool cleared = false; float respawnAt = 0; bool spawned = false; bool discovered = false; };

struct Bounty {
    std::string name, crime;
    int camp = 0, reward = 50;
    int status = 0;   // 0 posted, 1 accepted, 2 target dead, 3 paid
    Outfit outfit;
};

struct DialogLine { std::string speaker, text; bool player = false; float dur = 4; };

struct MenuItem { std::string label, detail; int price = 0; bool enabled = true; int id = 0; };

// people and animals of the main story (Story.cpp, Cutscene.cpp): Npc::story ids and Animal::herd tags
enum StoryCast { ST_SHERIFF = 1, ST_MARTHA = 2, ST_ORTEGA = 3, ST_GUS = 6, ST_MOSE = 7, ST_HATTIE = 8, ST_RUTH = 9,
                 ACT_ELI = 101, ACT_HOLLIS, ACT_VANE, ACT_GANG1, ACT_GANG2, ACT_GANG3, ACT_MOSE, ACT_REED };
enum StoryAnimal { TAG_DUCHESS = -77, TAG_COACH0 = -78, TAG_COACH1 = -79, TAG_DEADHORSE = -80, TAG_PROLOGUE_WOLF = 777 };
constexpr int kFinalChapter = 11;  // 1 Whiteout .. 10 Spring Thaw, 11 = the end

// One shot of a cutscene (Cutscene.cpp): a camera move, an optional line, and what the actors do
struct CutShot {
    float dur = 4;
    std::string who, text; bool player = false;   // subtitle (who empty: a caption)
    std::function<void(float t, Vec3& eye, Vec3& at, float& fov)> cam;
    std::function<void()> start;                  // once, as the shot begins (sets the scene up absolutely, so shots can be skipped)
    std::function<void(float t, float dt)> tick;  // every frame of the shot
    float fadeIn = 0, fadeOut = 0;                // seconds of fade from / to black at the shot's ends
    bool black = false;                           // the whole shot plays over black
};

struct Player {
    Vec3 pos, vel;
    float yaw = 0, speed = 0, walkPhase = 0;
    bool grounded = true, crouch = false, sprinting = false, mounted = false, swimming = false, winded = false;
    float health = 100, stamina = 100, steady = 100;
    float healthCore = 100, staminaCore = 100, steadyCore = 100;
    int money = 18;
    int weapon = 1;   // 1 revolver, 2 rifle
    int revolverClip = 6, revolverAmmo = 30, rifleClip = 8, rifleAmmo = 0;
    bool hasRifle = false, longBarrel = false, steadyUpgrade = false;
    int tonics = 2, horseTonics = 1;
    int pelts[5] = {};   // indexed by Species
    float reloadT = 0, fireCd = 0, recoil = 0, hurtT = 0, regenDelay = 0, drunk = 0, aimBlend = 0;
    bool aiming = false, steadyActive = false;
    float mountT = 0;
    float lean = 0, air = 0, land = 0, prevYaw = 0;   // animation state
    Outfit outfit;
    int kills = 0, animalsHunted = 0, bountiesDone = 0;
};

struct PlayerHorse {
    Animal a;
    float stamina = 100, speed = 0, gallopBoost = 0, bumpT = 0, idleT = 0, hoofAcc = 0;
    bool called = false;
    std::string name = "Juniper";
    int bond = 1; float bondXP = 0, brushT = 0;   // bond 1..4: brushing, patting and riding together
};

struct Settings {
    float mouseSens = 1.0f;
    bool invertY = false;
    int quality = 2;   // 0 low .. 3 ultra
};

class Game {
public:
    void Init();
    void Update(float realDt);
    void Draw();                 // 3D scene submission
    void DrawHud();              // UI (GameHud.cpp)
    void LoadSettings();
    void SaveSettings();
    void ApplyQuality(int q);

    GameState state = GS_LOADING;
    Screen screen = SCR_NONE;
    Camera cam;
    Environment env;
    float loadProgress = 0;
    std::string loadText = "Preparing the frontier";
    bool quitRequested = false;
    Settings opts;

    // ---------------------------------------------------------------- data
    Player pl;
    PlayerHorse horse;
    std::vector<Npc> npcs;
    std::vector<Animal> animals;
    std::vector<Bird> birds;
    std::vector<Particle> particles;
    std::vector<Note> notes;
    std::vector<TempLight> tempLights;
    bool hideUiThisFrame = false;
    float windmillAngle = 0, uiTime = 0;
    std::vector<Camp> camps;
    std::vector<Bounty> bounties;
    int activeBounty = -1;
    Vec3 waypoint; bool hasWaypoint = false;

    // ---------------------------------------------------------------- shared state
    float timeScale = 1, worldTime = 0, realTime = 0;
    float camYaw = 0, camPitch = 0.12f, camDist = 3.4f, camShoulder = 0.55f, camIdle = 0;
    Vec3 camSmoothTarget; float camSmoothYPrev = 0, camPullD = 0;
    bool cinematic = false; float cineT = 0; int cineShot = 0;
    Vec3 aimPoint; bool aimOnTarget = false;
    float aimKeyT = 0; bool aimLock = false;   // Q: hold to aim, tap to lock aim on (trackpad play)
    float hitMarker = 0, killMarker = 0, shake = 0;
    std::string prompt, prompt2;
    int promptAction = 0, promptTarget = -1;
    float deathT = 0, titleT = 0, fadeIn = 1;
    // vista cinematic
    int vistaPlace = -1; float vistaT = 0; Vec3 vistaCamFrom; float vistaYawFrom = 0, vistaPitchFrom = 0;
    // photo mode
    Vec3 photoPos; float photoYaw = 0, photoPitch = 0, photoFov = 55, photoSpeed = 8; int photoFilter = 0; bool photoHud = true, photoLetterbox = true;
    float flashT = 0;   // screenshot flash
    // shop
    ShopKind shopKind = SHOP_STORE; int menuSel = 0; std::string shopTitle, shopSub, shopMessage; float shopMsgT = 0;
    std::vector<MenuItem> shopItems;
    int settingsSel = 0; Screen settingsReturn = SCR_PAUSE;
    int pauseSel = 0, titleSel = 0;
    bool hasSave = false;
    bool noAutosave = false;              // tour / model viewer runs never touch save.txt
    float autosaveT = 0, saveIconT = 0;   // seconds since the last save; the HUD "Saved" mark
    int savedChapter = -1, savedStage = -1;
    float aimSnapT = 0;                   // just raised the gun: swing onto the nearest threat
    bool AimTarget(const Npc& n) const;
    float mapZoom = 1; Vec2 mapCenter; bool mapDragging = false; Vec2 mapDragStart;
    // town interaction points
    struct Spot { Vec3 pos; ShopKind kind; const char* name; };
    std::vector<Spot> spots;
    std::vector<int> lampProps, campfireProps;
    int activeInterior = -1;   // walk-in building lit as indoors this frame
    // the law (Law.cpp): witnesses, a wanted search, a bounty that sticks to your name
    enum LawState { LAW_CLEAN, LAW_WITNESSED, LAW_WANTED };
    LawState lawState = LAW_CLEAN;
    int lawBounty = 0, lawPending = 0, lawWave = 0;
    std::string lawCrime;
    Vec3 lawCenter;
    float lawRadius = 0, lawUnseenT = 0, lawSpawnT = 0, lawWitnessT = 0, lawIntimidT = 0, lawRecogT = 0, lawFlashT = 0;
    bool lawSeen = false;
    void Crime(Npc& victim, bool killed, const char* what = nullptr, int amount = 0);
    void StartWanted(const std::string& why);
    void EndWanted(bool escaped);
    void SpawnLawmen(int count);
    void UpdateLaw(float dt);
    void UpdateLawman(Npc& n, float dt, float dist);
    void LawOnDeath();
    void PayBounty();
    void DrawLawHud();
    // talking to people (Talk.cpp)
    int talkNpc = -1, holdupNpc = -1;
    std::string plSay, talkPrompt; float plSayT = 0;
    void InitNpcPersona(Npc& n, Rng& r);
    std::string NpcLine(Npc& n, int kind);
    void PlayerSays(const std::string& s);
    void NpcSay(Npc& n, const std::string& s, float delay = 0);
    void UpdateTalk(float dt);
    void DrawTalkHud();
    void CrimeRobbery(Npc& victim);
    // life on the trail (Encounters.cpp)
    int encounterSeq = 0; float encounterTimer = 150, hunterTimer = 90, chatterTimer = 0;
    void UpdateEncounters(float dt);
    void SpawnRobberyEncounter(const Vec3& at);
    void SpawnSnakebiteEncounter(const Vec3& at);
    void SpawnBountyHunters();
    void UpdateHunter(Npc& n, float dt, float dist);
    void TakeStagecoach(int town);
    void UpdateHorseBond(float dt);
    void AddHorseBond(float xp);
    void UpdateTownChatter(float dt);
    std::string SmallTalk(const Npc& n, bool opener);
    float combatT = 0;   // time since last combat
    float snowStorm = 0;   // a blizzard the story can call down (0..1); the high country also snows when it's grey
    float ambushTimer = 240, wolfTimer = 0, spawnTimer = 0, birdTimer = 0, thunderT = 30;
    int greetCooldown = 0;

    // ---------------------------------------------------------------- game.cpp
    void NewGame(bool opening = true);   // false when a save is about to be loaded on top
    bool SaveGame();
    bool LoadGame();
    void StartPlaying();
    void Notify(const std::string& title, const std::string& text, float dur = 5);
    void UpdatePlay(float dt, float realDt);
    void UpdatePlayer(float dt, float realDt);
    void UpdateHorse(float dt);
    void UpdateCamera(float realDt);
    void UpdateCombat(float dt, float realDt);
    void UpdateInteractions();
    void UpdateDiscovery(float realDt);
    void UpdatePhoto(float realDt);
    void UpdateTitle(float realDt);
    void FirePlayerWeapon();
    void DamagePlayer(float amount, const Vec3& from);
    void KillPlayer();
    void Respawn();
    void OpenShop(ShopKind k);
    void BuildShopItems();
    void ShopBuy(int id);
    void Sleep(float untilHour);
    void SetWaypoint(const Vec3& p) { waypoint = p; hasWaypoint = true; }
    Vec3 PlayerHead() const;
    Vec3 PlayerAimOrigin() const;
    bool Act(int vk, u32 padButton) const;
    bool InTown(const Vec3& p, float extra = 0) const;
    Vec3 TownPoint(float along, float side) const;
    void Shot(const Vec3& from, const Vec3& to, bool fromPlayer, bool rifle);

    // ---------------------------------------------------------------- gameworld.cpp
    void SetupWorldState();
    void UpdateNpcs(float dt);
    void UpdateOutlaw(Npc& n, float dt, float dist);
    void UpdateTownsfolk(Npc& n, float dt, float dist);
    void UpdateAnimals(float dt);
    void UpdateBirds(float dt);
    void UpdateParticles(float dt);
    void UpdateSpawning(float dt);
    void UpdateAmbience(float dt);
    void SpawnCamp(int ci);
    void SpawnTownsfolk();
    void SpawnHerd(Species sp, const Vec3& center, int count);
    void SpawnAmbush();
    void AlertCamp(int camp, const Vec3& toward);
    void GunshotHeard(const Vec3& pos, float radius);
    void KillNpc(Npc& n, const Vec3& dir);
    void KillAnimal(Animal& a);
    void MoveGround(Vec3& pos, const Vec3& vel, float dt, float radius);
    void Emit(const Particle& p) { if (particles.size() < 4000) particles.push_back(p); }
    void EmitDust(const Vec3& p, float amount, const Vec3& tint);
    void EmitMuzzle(const Vec3& p, const Vec3& dir);
    void EmitImpact(const Vec3& p, const Vec3& n, int kind);   // 0 dirt, 1 wood, 2 blood, 3 water, 4 rock
    void DrawActors();
    void DrawParticles();
    Outfit RandomOutfit(Rng& r, NpcRole role);
    int CampOfPlace(int place) const;
    Vec3 RandomLandPoint(const Vec3& c, float rmin, float rmax);

    // ---------------------------------------------------------------- cutscene.cpp
    std::vector<CutShot> cutShots; bool cutActive = false; size_t cutShown = (size_t)-1; float cutShotT = 0;
    struct Coach { bool active = false; float s = 0, speed = 0, yaw = 0, pitch = 0, roll = 0, off = 0, wheelTurn = 0; Vec3 pos; int horse[2] = {-1, -1}; } coach;
    bool hidePlayer = false, horseLost = false;
    void PlayCutscene(std::vector<CutShot> shots, int doneEvent);
    void UpdateCutscene(float dt, float realDt);
    void EndCutscene();
    void SkipCutscene();
    bool CutsceneCamera(Vec3& eye, Vec3& at, float& fov);
    void DrawCutsceneOverlay();
    Npc* Actor(int id);
    Npc& SpawnActor(int id, const char* name, NpcRole role, const Outfit& o, const Vec3& at, float yaw, bool mounted);
    void ActorWalk(Npc& n, const Vec3& to, float speed, float dt);
    void ActorRide(Npc& n, const Vec3& to, float speed, float dt);
    void ActorFire(Npc& n, const Vec3& at, bool rifle);
    int SpawnScriptedAnimal(Species sp, const Vec3& at, float yaw, const HorseLook& look);
    void ClearActors();
    void PlaceCoach(float s, float off);
    void UpdateCoach(float dt);
    void DrawCoach();
    void SetWreckVisible(bool on);
    Vec3 RoadAt(float s, float off) const;   // a point on the high road, s metres from Elk Pass, off metres to the side
    float RoadYaw(float s) const;            // facing up the road
    Outfit EliOutfit() const;
    Outfit MoseOutfit() const;
    Outfit VaneOutfit() const;
    Outfit ReedOutfit() const;
    HorseLook MuleLook() const;
    void CutOpening();
    void CutElkPass();
    void CutRattlersDen(int leader);
    void CutDryCreek(int leader);
    void CutEnding();

    // ---------------------------------------------------------------- story.cpp
    int chapter = 0, stage = 0;            // main story progress (0 = not started, kFinalChapter = finished)
    int storyFlags = 0;                    // one-off story beats already seen (Story.cpp)
    std::string objective; Vec3 objectivePos; bool hasObjective = false;
    std::vector<DialogLine> dialog; size_t dialogIdx = 0; float dialogT = 0; int talkTarget = -1, talkStory = 0, dialogEvent = 0;
    float cardT = -1; std::string cardKicker, cardTitle;
    int storyPelts = 0; float storyTimer = 0;
    void StoryStart();
    void StorySkipPrologue();              // testing: straight to Harlow's Rest, chapter 2
    void StoryResume();                    // after loading a save: the scene the chapter needs
    void PrologueMorning(bool resume = false);
    Vec3 JuniperSpot() const;
    void StoryUpdate(float dt, float realDt);
    void StoryChapter(int c);
    void StoryRefresh();                   // objective text + waypoint from chapter/stage
    void StoryEvent(int id);
    void StoryEnsureNpcs();
    void StoryOnRespawn();
    void StoryTalk(int npcIndex);
    bool StoryCanTalk(const Npc& n) const;
    void StartDialog(const std::vector<DialogLine>& lines, int npcIndex, int doneEvent);
    bool DialogSpeakerIsPlayer() const { return dialogT > 0 && dialogIdx < dialog.size() && dialog[dialogIdx].player; }
    void UpdateStoryNpc(Npc& n, float dt, float dist);
    void DrawStory();
    int FindStoryNpc(int id) const;
    int PlaceIndex(const char* name) const;

    // ---------------------------------------------------------------- gamehud.cpp
    void DrawPlayHud();
    void DrawMinimap(float cx, float cy, float r);
    void DrawCompass();
    void DrawCores(float x, float y);
    void DrawNotes();
    void DrawMap();
    void DrawPause();
    void DrawSettings();
    void DrawControls();
    void DrawShop();
    void DrawTitle();
    void DrawLoading();
    void DrawDeath();
    void DrawPhotoHud();
    void DrawVistaCard();
    int MenuList(const std::vector<std::string>& items, int& sel, float x, float y, float size, float spacing, Align a, const std::vector<bool>* enabled = nullptr);
    void HandleSettingsInput();
    void HandleMapInput();
    Vec2 WorldToMap(const Vec3& p, float x0, float y0, float size) const;
};
extern Game g_game;
