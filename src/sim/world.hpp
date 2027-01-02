// Milestone-0 simulation: a placeholder player on flat ground with a scrolling camera.
// It exists to exercise the fixed timestep, fixed-point maths, RNG and replay machinery.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/fixed.hpp"
#include "core/rng.hpp"
#include "sim/input.hpp"

namespace ws {

inline constexpr int kSimHz = 60;  // fixed timestep rate
// Lives of a new game and after a continue; two playing together share them and begin with twice as many.
inline constexpr int kStartLives = 3;

inline constexpr uint8_t kCueWorld = 0x80;
inline constexpr uint8_t kHitFlash = 4;  // frames a creature that has been struck may be drawn lighter

struct Enemy {
    // Two playing together, hard: the blow more it takes has been given, and nothing reaches it while this runs.
    bool spared = false;
    uint8_t spared_wait = 0;
    // For the picture only, and not saved: the frames left of the flash of a blow, and the hit points last seen.
    uint8_t flash = 0;
    uint16_t seen_hits = 0;
    bool quick = false;  // one in four, drawn as it is made: the one that moves a pace faster
    uint8_t deflects = 0;  // blows a shield has taken (for the sound)
    enum class State : uint8_t { kWalking, kStunned, kDying, kGone, kAttacking, kAsleep, kAbsent };
    static constexpr uint16_t kNoHome = 0xFFFF;
    uint16_t home = kNoHome;  // index into Level::spawns; none for enemies made by other enemies
    uint16_t wait = 0;        // frames until it may be created (first slot of a generator: until the next one)
    State state = State::kWalking;
    uint8_t kind = 0;  // index into Level::enemy_kinds
    bool right = false, falling = false, second_leg = false;
    bool stopped = false;  // hit once, stays where it is
    bool stood = false;    // a walker that has had ground under it
    bool pinned = false;   // ran into a wall while falling: no more sideways movement until it lands
    uint8_t pace = 0;
    bool head_right = false;  // throwers turn their head on its own
    uint8_t side = 0;          // nest: puddle size; creature: surface it clings to (quarter turns)
    bool crawler = false;      // hatched by a nest
    bool born = false;         // a dragon left by a beaten winged one; forgotten once gone
    bool thrown = false;       // beaten by a charging player: flies off and out of the picture
    Fixed drop_y{}, floor_y{};  // nest: the falling drop and the floor under it
    // Styles other than the walker drive their own animation and phases.
    uint8_t stage = 0;
    uint8_t pose = 0;  // ws::EnemyAction
    uint16_t pose_age = 0;
    Fixed vx{};
    Fixed goal_x{}, goal_y{}, anchor_y{};  // path flyers: speeds being approached; bats: home height
    int32_t acc_x = 0, acc_y = 0;          // size of the steps towards them
    uint8_t step = 0;                       // position in a list of headings, a script or the swoop
    uint16_t hits = 1;
    uint16_t turn_timer = 1;
    uint16_t timer = 0;  // of the stunned, dying and attacking states
    uint16_t attack_timer = 0;
    uint32_t age = 0;    // frames walked, for the animation
    Fixed x{}, y{};      // bottom centre
    Fixed vy{};
};

// Something flying that hurts on contact.
struct Shot {
    static constexpr uint8_t kPlain = 0xFF;  // no sprite: drawn as its box
    uint8_t kind = 0;                        // index into Level::enemy_kinds, for the art
    uint8_t look = kPlain;                   // ws::EnemyAction
    bool mirrored = false;
    int16_t box_x = 0, box_y = 0, box_w = 0, box_h = 0;  // already turned the right way
    uint16_t age = 0;
    uint16_t life = 0;  // embers: frames left to live, they stay and keep hurting
    static constexpr uint8_t kOrb = 1;      // steers for the player and bounces; lasts while its owner does
    static constexpr uint8_t kArrow = 2;  // turns towards the player one heading at a time; dies on contact
    static constexpr uint8_t kBoomerang = 3;  // slows down and comes back; `heading` 1: it was thrown leftwards
    static constexpr uint8_t kOrbTrap = 4;    // of a boss: flies `coast` frames, then stays where it is for a while
    static constexpr uint8_t kSpit = 5;     // the last boss's little head: falls, follows, stops and fires
    static constexpr uint8_t kDart = 6;     // what the little head fires: follows the player for a while
    static constexpr uint8_t kPeek = 7;     // harmless: the little face in an emptied socket
    static constexpr uint8_t kEyeball = 8;  // harmless: an eye falling out; `frame` is where it looks, `owner` its gravity
    static constexpr uint8_t kPopping = 9;  // harmless: an orb or a little head going; `owner` frames long
    uint8_t guide = 0;    // 0: flies straight; guided ones (but the harmless two) can be stomped and struck down
    uint8_t coast = 0;    // orb: frames without steering; arrow: frames to its next turn
    uint8_t heading = 0;  // arrow
    uint16_t frame = 0;   // arrow: index into its frames
    uint16_t owner = 0;   // index into World::enemies
    Fixed x{}, y{}, vx{}, vy{};
};
inline constexpr size_t kMaxShots = 64;

// Something a helmet power sends out. It hurts enemies, never the player. Boxes are already turned the right way.
struct Attack {
    enum class Kind : uint8_t { kBolt, kStrike, kSweep, kToss, kWave, kBeam, kPuff };
    Kind kind = Kind::kBolt;
    bool mirrored = false;
    int16_t box_x = 0, box_y = 0, box_w = 0, box_h = 0;  // from the position
    uint16_t age = 0;
    uint8_t bounces = 0;  // a toss: bounces it has left
    Fixed x{}, y{}, vx{}, vy{};
};
inline constexpr size_t kMaxAttacks = 16;

// One gem of the diamond power (src/sim/diamond_power.hpp). Which fields it uses depends on the effect.
struct Gem {
    Fixed x{}, y{}, vx{}, vy{};
    int32_t radius = 0;           // circling: pixels, 16.16
    int16_t sx = 0, sy = 0;       // in the picture (bouncing and sweeping); sy also the height of a ring
    std::array<int16_t, 6> trail{};  // a train: where the one ahead was, three frames of it
    uint8_t angle = 0;            // 256ths of a turn
    int8_t size = 0;              // 0..6; kGemLife and kGemHealth are pictures of their own; -1 not shown
    uint8_t state = 0;
};
inline constexpr int8_t kGemLife = 7, kGemHealth = 8;
struct DiamondPower {
    uint8_t index = 0;  // 0 none, else 1 + the place in the original's table of effects
    int16_t timer = 0;
    uint8_t count = 0;  // gems falling
    std::vector<Gem> gems;
};

// Harmless bits thrown off by what breaks (src/sim/effects.hpp); for the eye only.
struct Chip {
    enum class Kind : uint8_t {
        kShell,   // of a turret or a creature of a nest: falls and bounces twice
        kCover,   // of a flying machine: falls through everything, turning over
        kLeaf,    // what circled above a splitter: sways down
        kSplash,  // of a bat's egg
    };
    Kind kind = Kind::kShell;
    uint8_t art = 0;   // index into Level::enemy_kinds
    uint8_t hits = 0;  // a shell: what it has run into
    int8_t slope = 0;  // a shell touching one, to come off it next frame (slope_contact)
    bool mirrored = false;
    uint16_t age = 0;
    Fixed x{}, y{}, vx{}, vy{};
};
inline constexpr size_t kMaxChips = 40;

// Something that came out of a prize box (src/sim/items.hpp): it waits to be picked up, or (score and diamond bursts) is
// only on its way to the counters. `kind` is the content of the box.
struct Item {
    uint8_t kind = 0;
    uint16_t age = 0;
    uint8_t wait = 0;  // frames before it comes out of its box
    Fixed x{}, y{};  // bottom centre
    Fixed vy{};
    Fixed vx{};  // two together: a diamond thrown out of a box, which slides a little where it lands
};
inline constexpr size_t kMaxItems = 16;
// Marks on an item's kind when two play together. The first: it is the second player's (a helmet to take, diamonds on
// their way to that counter). The other: a helmet still on its way out to one side.
inline constexpr uint8_t kItemForPartner = 0x40, kItemSideways = 0x80, kItemKind = 0x3F;
// A player who has fallen waits in a bubble: for so many frames, or (no life to spare) until the level is over.
inline constexpr uint16_t kBubbleFrames = 180, kBubbleStays = 0xFFFF;
inline constexpr uint16_t kBubbleShort = 15;  // for one only left behind
inline constexpr uint16_t kBubbleHold = 20;   // frames before a button can burst it
// One who falls while the other plays on is seen to die, is away for this long, and then comes back in the bubble. In the
// meantime `dying` is kDyingAway once the body has left the picture.
inline constexpr uint16_t kBubbleWait = 4 * 60;
inline constexpr uint8_t kDyingAway = 3;
inline constexpr uint8_t kBurstFrames = 42;   // what is left of a burst bubble, on screen
struct Burst {
    Fixed x{}, y{};   // the feet of who was inside
    uint8_t age = 0;  // 0: none
};

// Things that happened during the last step, for the sound (not part of the state hash).
enum SoundEvent : uint32_t {
    kEventJump = 1u << 0,
    kEventItem = 1u << 1,
    kEventHurt = 1u << 2,
    kEventBlock = 1u << 3,
    kEventPower = 1u << 4,
    kEventPrize = 1u << 5,
    kEventSlide = 1u << 6,
    kEventRise = 1u << 7,
    kEventCrumble = 1u << 8,
    kEventBounce = 1u << 9,
    kEventBonus = 1u << 10,
    kEventBeam = 1u << 11,  // the two of helmet 4; kEventPower is the attack of helmets 3, 5 and 8
    kEventWave = 1u << 12,
    kEventTrapStart = 1u << 13,  // the timed traps' own sound starts and stops
    kEventTrapStop = 1u << 14,
    kEventTrapColumn = 1u << 15,  // the player was hurt by a column, by a ball
    kEventTrapBall = 1u << 16,
};

// A hidden block the beam of helmet 4 has shown: it hides again after kPeekFrames unless something changed it.
struct Peek {
    uint32_t cell = 0;  // map index
    uint16_t was = 0;   // the block shown while it was hidden
    uint16_t age = 0;
};
inline constexpr uint16_t kPeekFrames = 300;
inline constexpr uint8_t kCharged = 255;

// One who plays: where they are, what they are doing and what they wear.
inline constexpr int kViewWidthClassic = 320, kViewWidthWide = 400;

struct Player {
    Fixed x = Fixed::from_int(32);  // horizontal centre of the player
    Fixed y = Fixed::from_int(0);   // feet position, set to ground on first step
    Fixed vx{};
    Fixed vy{};
    bool on_ground = false;
    bool crouching = false;  // level play only, as are the fields below
    bool facing_left = false;
    uint8_t action = 0;       // ws::Action
    uint16_t anim_phase = 0;  // 8.8 frame counter of the current walk/crawl cycle
    uint8_t exit_timer = 0;   // frames spent standing on an exit; once dead, frames since (no helmet changing)
    int health = 0;
    int hurt_timer = 0;  // frames of invulnerability left
    bool dead = false;
    // The death as it is shown (0xB79C): 0 not yet, 1 struck (thrown up, then down), 2 fallen out of the level.
    uint8_t dying = 0;
    bool gone = false;  // it has left the picture: the life can be taken
    bool latched = false;  // something clings to the player: jumps are weaker
    // What touching an enemy or its shots does comes to the player on the next frame: a hit, or the bounce of a stomp
    // from where he was before the touch.
    bool struck = false;
    // An enemy touched the player on this frame, and on the last one: only the first frame of a touch can be a stomp.
    bool touching = false;
    bool touched_before = false;
    int32_t bounce = 0;  // upward speed; 0 for none
    Fixed bounce_x{}, bounce_y{};
    // Helmet powers (src/sim/powers.hpp). Helmet 0 is none; the helmet is kept when a level starts over.
    uint8_t helmet = 0;
    uint8_t picked = 0;  // a helmet touched on this frame, not yet put on
    // A helmet being taken off (`change_from`, its animation backwards) and put on: the player holds still meanwhile.
    uint8_t change_from = 0;
    uint16_t change_age = 0, change_length = 0;  // 0 = not changing
    uint16_t last_input = 0;                     // held on the last frame outside a change
    bool stale_input = false;                    // a change has just ended: that input acts once more
    bool walking = false;                        // on the ground and under way: not the original's standing state
    bool prev_special = false;
    uint8_t pose = 0;       // 0 none, else 1 + ws::PowerAction of the pose being shown
    uint16_t pose_age = 0;  // frames since the pose began (or since the spin began)
    bool spinning = false;  // helmet 2: a jump from the ground is a spin until the player lands
    std::vector<Attack> attacks;
    DiamondPower diamond_power;  // each player's own
    int diamonds = 0;            // each player's own, kept when a level starts; helmet 4's wave costs two
    uint8_t health_bonus = 0;    // hit points the diamond power has added (0xFC4A), kept until a death
    uint8_t mask_bonus = 0;      // and those of the hack Hacks::mask, gone with another helmet or a death
    bool air_jumped = false;     // the jump Hacks::kDouble gives in the air has been made
    bool on_mate = false;        // standing on the other player's head (Hacks::solid)
    int8_t against_wall = 0;       // the side of a wall bumped into in the air, -1 or 1
    int32_t riding = 0;        // underfoot: a platform, 1-based, or a countdown block's lid, -1 down; 0 none
    int32_t landing_vy = 0;    // how fast the player came down on it
    bool wants_ledge = false;  // jump pressed in the air: try the ledge after the vertical movement
    bool stalled = false;     // bumped into a wall in the air: no steering on the next frame
    int8_t nudge = 0;      // the pixel owed this frame for having got past that wall
    bool changing_stance = false;  // getting down or up this frame: the player does not move
    bool kicked_off = false;  // helmet 9: left a wall with a kick on this frame
    bool hovered = false;     // helmet 9: has stopped on the wall it is on and now floats down it
    uint8_t thrust = 0;       // helmet 3 falling with the special button held: the sword points down, 1..127
    uint8_t surface = 0;      // what is underfoot: 0 normal, 1 ice, 2 rubber
    uint8_t charge = 0;       // helmet 7 running: builds up to kCharged, then it knocks down walls and enemies
    int32_t lift = 0;         // helmet 2 spinning: what is added to vy each frame
    bool flipped = false;     // helmet 1 upside down: gravity pulls up and the ceiling is the ground
    uint8_t flipping = 0;     // the board turning over (1..31), 0 = not
    bool climbing = false;    // helmet 6: hanging on the wall the player faces
    int32_t climb_accel = 0;  // 16.16, added to the vertical speed each frame
    uint8_t climb_phase = 0;  // 0..191, three poses of 64
    uint8_t hoisting = 0;     // frames left of hauling onto a ledge, during which nothing moves him
    // Which picture of a helmet's own moving parts: helmet 2, the spin in 256ths; helmet 1, the flame behind the
    // board; helmet 5, the gunner (0x100 = ducked, the low byte counts down while he moves).
    uint16_t spin_phase = 0;
    bool prev_jump = false;
    uint16_t look_down = 0;  // frames crouching with down held: from 30 on the camera looks down (0xFB58)
};

// What those who play share: the level's creatures and things, the clock, the counters and the camera.
struct Match {
    uint16_t helmets_found = 0;  // bit n: helmet n has been put on in this game (the help at the pause); not hashed
    std::vector<Peek> peeks;
    uint32_t frame = 0;
    bool finished = false;    // the level has been left: go to `to_level`
    uint16_t warp = 0;        // the secret way out of level 4: frames until it takes him, 0 none
    uint16_t to_level = 0;
    bool to_point = false;    // arrive at (to_x, to_y) instead of the level's start
    int16_t to_x = 0, to_y = 0;
    std::vector<Enemy> enemies;
    std::vector<Shot> shots;
    bool arriving = true;  // until enemies are first created: then they may appear in view
    // Counters and pick-ups; all of them stay when a level starts, a lost life clears the helmet.
    int lives = kStartLives;
    int continues = 3;       // spent on the game over screen to carry on; a new game has three (0x06AA)
    // Frames of play left; three minutes for each level number, and the player dies when they run out.
    uint32_t time_left = 3 * 60 * 60;
    bool was_hit = false;    // on this try at the level: the "no hit" bonus is lost
    bool took_item = false;  // and the "no prize" one
    uint32_t play_ticks = 0;  // frames the clock has run, for the speed bonus
    bool game_over = false;  // the last life is gone; the caller shows the end screen and starts anew
    uint32_t score = 0;
    std::vector<Item> items;
    uint32_t events = 0;      // SoundEvent bits of the last level step
    // The boxes of lives, clocks and continues emptied so far (0x10848): they give a diamond from then on. `place` is
    // the number of the level being played, set from outside; both outlast a level.
    uint16_t place = 0;
    std::vector<uint32_t> emptied;
    // Two playing together: creatures are a pace faster and take a blow more. A setting, not part of a saved game: the
    // caller sets it before each step.
    bool hard_two = false;
    // The hacks of the menu, settings as well: none of them is the original's.
    struct Hacks {
        bool lives = false, time = false, diamonds = false;  // they do not run out
        bool mask = false;  // the helmet already worn, taken again, adds a hit point (up to kHackHealthCap)
        bool items = false;       // what comes out of the boxes lies there until it is taken
        bool invincible = false;  // creatures, traps and hail take nothing (falls, crushing and the wall still kill)
        enum Jump : uint8_t { kPlain, kDouble, kMoon, kJumps };
        uint8_t jump = kPlain;  // one more jump in the air, or half the weight
        bool solid = false;     // two together cannot go through each other, push, and stand on one another
    };
    Hacks hacks;
    // How wide the picture is: the original's, or the wide one, where all that goes by the picture's sides (the camera,
    // what comes to life, what is left behind) goes by the wider ones. A setting like the one above: see set_view_width.
    int view_width = kViewWidthClassic;
    int beyond() const { return view_width - kViewWidthClassic; }  // what the wide picture has over the original's
    bool motor = false;         // a flying machine is close enough to be heard
    uint8_t loops = 0;          // kLoop*: the sounds that go round for as long as what makes them is there
    // Sounds of the last level step, by the original's sequence numbers (all below 0x80); not hashed. kCueWorld marks
    // one that the level makes rather than those who play: creatures, shots, weather (they are heard on their own).
    std::vector<uint8_t> cues;
    std::vector<uint8_t> partner_cues;  // the same for what the second of two playing together does; not saved either
    uint32_t changes = 0;     // running hash of the blocks changed in the level
    std::vector<Chip> chips;
    struct Drilled {
        uint32_t cell;
        bool right;  // the way the drill goes
    };
    std::vector<Drilled> drilled;  // cells the enemies broke into this frame; the level applies them
    Fixed camera_x{};
    Fixed camera_y{};  // only moves in level play
    Fixed wall_x{};      // the advancing wall (0xFAC4) and its speed, which grows from rest
    int32_t wall_speed = 0;
    Rng rng{};
};

// The secret way (0x10AC2, 0xD980): a 10000 taken on level 4 with 100000 points or more. A second later everything but
// the players is cleared away and stands still; the colours start to run wild shortly after, and about five seconds
// later level 1F starts with no helmet and 1000001 points. Frames counted down in Match::warp.
inline constexpr uint16_t kWarpShow = 314;                    // left when the colours start (measured)
inline constexpr uint16_t kWarpFrames = 60 + 43 + kWarpShow;  // from the pickup
inline constexpr uint16_t kWarpClear = kWarpFrames - 60 - 36;  // left when the picture is cleared

// While the colours run the scenery behind the blocks goes too, a sixteenth every three frames (0xC378); each of those
// steps holds the colours up for a frame. How many sixteenths are gone with `warp` frames left.
inline int warp_dissolve(uint16_t warp) {
    const int age = warp != 0 ? kWarpShow - warp : 0;
    return age < 2 ? 0 : age >= 47 ? 16 : (age - 2) / 3 + 1;
}

// World::loops.
constexpr uint8_t kLoopDriller = 1, kLoopBiter = 2, kLoopClock = 4;

// The state of play. The player it derives from is the one the rules are being run for; a second one, when there is
// one, is exchanged with it (see docs/public/DECISIONS.md, D20).
struct World : Player, Match {
    std::optional<Player> partner;  // the second of a game played together
    // Prize boxes last struck by the second player and still bouncing: what they give without a touch is theirs.
    std::vector<uint32_t> second_boxes;
    std::array<uint16_t, 2> bubble{};  // frames each is still in their bubble, 0 in play: the first, the partner
    bool swapped = false;  // the second player is standing in as the first, who is in a bubble
    // The second was the last in play and fell: the death shown in the first one's place is theirs, and is drawn so.
    bool second_fell = false;
    std::array<Burst, 2> bursts{};  // bubbles just burst, for the picture
    // Two together: the point the camera looked at last (across, down; -1 before the first), and how far it still is from
    // where it should be, after that has jumped.
    std::array<int, 2> look{-1, -1}, glide{};
    std::array<int, 2> partner_spike{-1, -1};  // the partner's block when spiked blocks were last looked for
    // With two: the SoundEvent bits each of them is to feel in their controller, the first and the partner. Not hashed.
    std::array<uint32_t, 2> felt{};
    std::array<uint32_t, 2> taken{};  // of this frame: what each picked up, told the same way
    // For the checks: the creature (its place in `enemies`) that takes a blow on this frame as if landed on, or -1.
    // Set from outside and used up by the step; not saved.
    int strike = -1;
    static constexpr int kGroundY = 160;  // pixel row of the ground surface
    static constexpr int kLevelWidth = 1024;  // pixels
};

void world_init(World& w);
void world_step(World& w, Input in);
uint64_t world_hash(const World& w);

}  // namespace ws
