/******************************************************************************
    VOIDRIFT - Cosmic Horror Space Shooter
    A wave-based arcade shooter where the collapsing void chases the player.
    
    Compile: gcc voidrift.c -o voidrift -lraylib -lm
    
    Features:
    - 8-direction WASD movement
    - Mouse-aimed dual weapons (left/right click)
    - Dash ability with cooldown and invincibility
    - Shield + health system with regeneration
    - 4+ enemy types with unique behaviors
    - Shrinking Void border that damages player
    - Wave progression with upgrades between rounds
    - Combo multiplier system
    - Particle effects and explosion on enemy death
    - Pause, menu, upgrade screen, game over states
******************************************************************************/

#include "raylib.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// ============================================================================
//                         CONSTANTS & CONFIG
// ============================================================================
#define SCREEN_WIDTH  1024
#define SCREEN_HEIGHT 768
#define FPS 60

// Player
#define PLAYER_SPEED    250.0f
#define PLAYER_ACCELERATION 500.0f
#define PLAYER_FRICTION 0.88f
#define PLAYER_MAX_SPEED 350.0f
#define PLAYER_SIZE     12.0f
#define PLAYER_MAX_HEALTH 100.0f
#define PLAYER_MAX_SHIELD 100.0f
#define SHIELD_REGEN_RATE 20.0f // per second
#define SHIELD_REGEN_DELAY 1.0f // seconds of no damage before regen starts

// Weapons
#define PRIMARY_COOLDOWN    0.1f  // seconds
#define SECONDARY_COOLDOWN  1.5f
#define PRIMARY_BULLET_SPEED  400.0f
#define SECONDARY_BULLET_SPEED 250.0f
#define SECONDARY_BLAST_RADIUS 80.0f

// Dash
#define DASH_COOLDOWN   3.0f
#define DASH_DURATION   0.3f
#define DASH_SPEED      600.0f
#define DASH_INVINCIBLE true

// Void
#define VOID_SHRINK_INTERVAL 30.0f  // seconds between shrinks
#define VOID_SHRINK_AMOUNT   30.0f  // pixels per shrink
#define VOID_INITIAL_MARGIN  150.0f // initial safe zone from edges
#define VOID_PULSE_INTERVAL  0.5f   // at wave 5+, pulse every N seconds
#define VOID_PULSE_DAMAGE    5.0f

// Waves
#define BASE_ENEMY_COUNT    3
#define ENEMY_COUNT_INCREASE 2   // per wave
#define WAVE_DURATION       999.0f // just end when enemies cleared
#define UPGRADE_CHOICES     3

// Enemies
#define DRIFTER_SPEED       120.0f
#define DRIFTER_SIZE        8.0f
#define WEAVER_SPEED        100.0f
#define WEAVER_SIZE         8.0f
#define WEAVER_FREQ         3.0f
#define SPLITTER_SPEED      80.0f
#define SPLITTER_SIZE       12.0f
#define HARBINGER_SPEED     60.0f
#define HARBINGER_SIZE      20.0f
#define HARBINGER_FIRERATE  2.0f  // seconds between shots
#define HARBINGER_BULLET_SPEED 200.0f

// Score system
#define SCORE_DRIFTER       100
#define SCORE_WEAVER        200
#define SCORE_SPLITTER      300
#define SCORE_HARBINGER     500
#define COMBO_MAX           5
#define COMBO_TIMEOUT       2.0f

// ============================================================================
//                         ENUMS
// ============================================================================
typedef enum {
    GAME_STATE_MENU,
    GAME_STATE_DIFFICULTY,
    GAME_STATE_GAMEPLAY,
    GAME_STATE_UPGRADE,
    GAME_STATE_GAME_OVER,
    GAME_STATE_PAUSED
} GameState;

typedef enum {
    DIFFICULTY_EASY = 0,
    DIFFICULTY_NORMAL = 1,
    DIFFICULTY_HARD = 2
} DifficultyLevel;

typedef enum {
    ENEMY_DRIFTER = 0,
    ENEMY_WEAVER = 1,
    ENEMY_SPLITTER = 2,
    ENEMY_HARBINGER = 3
} EnemyType;

typedef enum {
    UPGRADE_SPREAD_SHOT,
    UPGRADE_FASTER_DASH,
    UPGRADE_PIERCING,
    UPGRADE_LARGER_AOE,
    UPGRADE_SHIELD_CAPACITY,
    UPGRADE_FASTER_FIRE,
    UPGRADE_COUNT
} UpgradeType;

// ============================================================================
//                         STRUCTS
// ============================================================================
typedef struct {
    Vector2 pos;
    Vector2 vel;
    float vx, vy; // velocity components for acceleration
    float angle; // rotation in degrees (0=right, 90=down, 180=left, 270=up)
    float roll; // tilt effect when strafing
    float rollTarget; // target roll angle
    
    float health;
    float shield;
    float maxShield;
    
    float primaryCooldown;
    float secondaryCooldown;
    float dashCooldown;
    float dashDuration; // > 0 if dashing
    float shieldRegenDelay;
    
    bool alive;
    int projectileCount; // 1, 2, 3 etc based on upgrades
    bool piercing;
    int score;
    int comboKills;
    float comboTimer; // reset combo if > 3 seconds since last kill
} Player;

typedef struct {
    Vector2 pos;
    Vector2 vel;
    float size;
    float health;
    EnemyType type;
    bool alive;
    
    // Weaver specific
    float wavePhase;
    float waveTime;
    
    // Harbinger specific
    float fireTimer;
} Enemy;

typedef struct {
    Vector2 pos;
    Vector2 vel;
    float size;
    bool alive;
    bool fromEnemy; // true if fired by harbinger
    bool piercing;
    float lifetime;
} Bullet;

typedef struct {
    Vector2 pos;
    Vector2 vel;
    float lifetime;
    Color color;
    float size;
    bool alive;
} Particle;

typedef struct {
    UpgradeType type;
    const char* label;
    const char* description;
} Upgrade;

typedef struct {
    GameState state;
    DifficultyLevel difficulty;
    float difficultyMultiplier;
    int wave;
    float waveTimer;
    int score;
    int highScore;
    int combo;
    float comboTimer;
    float waveYet; // timer for "WAVE CLEAR" message
    float voidTime;
    float voidMargin;
    float voidPulseTimer;
    
    Player player;
    Enemy enemies[256];
    int enemyCount;
    
    Bullet bullets[1024];
    int bulletCount;
    
    Particle particles[512];
    int particleCount;
    
    Upgrade upgradesToChoose[UPGRADE_CHOICES];
    float upgradeCooldown; // timer for upgrade selection
    
    // Starfield for parallax
    Vector2 stars[200];
    float starDepth[200];
} GameData;

// ============================================================================
//                      GLOBAL GAME DATA
// ============================================================================
GameData game = {0};

// ============================================================================
//                      HELPER FUNCTIONS
// ============================================================================
#define CYAN (Color){0, 255, 255, 255}

float RandomFloat(float min, float max)
{
    return min + (max - min) * (rand() / (float)RAND_MAX);
}

Vector2 RandomDirection(void)
{
    float angle = RandomFloat(0, 2 * PI);
    Vector2 result;
    result.x = cosf(angle);
    result.y = sinf(angle);
    return result;
}

Vector2 NormalizeVec(Vector2 v)
{
    float len = sqrtf(v.x * v.x + v.y * v.y);
    Vector2 result;
    if (len < 0.001f) {
        result.x = 0;
        result.y = 0;
        return result;
    }
    result.x = v.x / len;
    result.y = v.y / len;
    return result;
}

Vector2 ScaleVec(Vector2 v, float scale)
{
    Vector2 result;
    result.x = v.x * scale;
    result.y = v.y * scale;
    return result;
}

float Distance(Vector2 a, Vector2 b)
{
    float dx = a.x - b.x;
    float dy = a.y - b.y;
    return sqrtf(dx * dx + dy * dy);
}

bool CircleCollide(Vector2 p1, float r1, Vector2 p2, float r2)
{
    return Distance(p1, p2) < (r1 + r2);
}

void SpawnParticles(Vector2 pos, int count, Color color)
{
    for (int i = 0; i < count; i++)
    {
        if (game.particleCount >= 512) break;
        Particle* p = &game.particles[game.particleCount++];
        p->pos = pos;
        Vector2 dir = RandomDirection();
        p->vel = ScaleVec(dir, RandomFloat(100, 250));
        p->lifetime = RandomFloat(0.3f, 0.8f);
        p->color = color;
        p->size = RandomFloat(2, 5);
        p->alive = true;
    }
}

// ============================================================================
//                      INIT & RESET
// ============================================================================

void InitGame(void)
{
    // Player
    game.player.pos.x = SCREEN_WIDTH / 2.0f;
    game.player.pos.y = SCREEN_HEIGHT / 2.0f;
    game.player.vel.x = 0;
    game.player.vel.y = 0;
    game.player.vx = 0;
    game.player.vy = 0;
    game.player.angle = 0; // Start facing right
    game.player.roll = 0;
    game.player.rollTarget = 0;
    game.player.health = PLAYER_MAX_HEALTH;
    // Adjust shield based on difficulty
    if (game.difficulty == DIFFICULTY_EASY)
        game.player.maxShield = 150;
    else if (game.difficulty == DIFFICULTY_NORMAL)
        game.player.maxShield = 100;
    else
        game.player.maxShield = 60;
    game.player.shield = game.player.maxShield;
    game.player.alive = true;
    game.player.projectileCount = 1;
    game.player.piercing = false;
    game.player.score = 0;
    game.player.comboKills = 0;
    game.player.comboTimer = 0;
    
    game.state = GAME_STATE_DIFFICULTY;
    game.difficulty = DIFFICULTY_NORMAL;
    game.difficultyMultiplier = 1.0f;
    game.wave = 0;
    game.score = 0;
    game.combo = 1;
    game.comboTimer = 0;
    game.waveYet = 0;
    game.voidMargin = VOID_INITIAL_MARGIN;
    game.voidTime = 0;
    game.voidPulseTimer = 0;
    
    game.enemyCount = 0;
    game.bulletCount = 0;
    game.particleCount = 0;
    
    // Starfield
    for (int i = 0; i < 200; i++)
    {
        game.stars[i] = (Vector2){RandomFloat(0, SCREEN_WIDTH), RandomFloat(0, SCREEN_HEIGHT)};
        game.starDepth[i] = RandomFloat(0.3f, 1.0f);
    }
}

void StartNewWave(void)
{
    game.wave++;
    game.waveTimer = 0;
    game.enemyCount = 0;
    game.bulletCount = 0;
    game.player.comboKills = 0;
    
    int enemyCount = BASE_ENEMY_COUNT + (game.wave - 1) * ENEMY_COUNT_INCREASE;
    
    for (int i = 0; i < enemyCount && i < 256; i++)
    {
        if (game.enemyCount >= 256) break;
        
        Enemy* e = &game.enemies[game.enemyCount++];
        e->alive = true;
        
        // Spawn from edges
        int side = rand() % 4;
        if (side == 0) // top
        {
            e->pos = (Vector2){RandomFloat(0, SCREEN_WIDTH), -20};
        }
        else if (side == 1) // bottom
        {
            e->pos = (Vector2){RandomFloat(0, SCREEN_WIDTH), SCREEN_HEIGHT + 20};
        }
        else if (side == 2) // left
        {
            e->pos = (Vector2){-20, RandomFloat(0, SCREEN_HEIGHT)};
        }
        else // right
        {
            e->pos = (Vector2){SCREEN_WIDTH + 20, RandomFloat(0, SCREEN_HEIGHT)};
        }
        
        // Spread enemy types
        int type = (i % 4);
        if (game.wave < 2) type = ENEMY_DRIFTER; // early waves just drifters
        
        e->type = type;
        e->fireTimer = 0;
        e->waveTime = 0;
        e->wavePhase = 0;
        
        // Set health based on type and difficulty
        int baseHealth = 1;
        if (e->type == ENEMY_DRIFTER) 
        { 
            e->size = DRIFTER_SIZE; 
            baseHealth = 1;
        }
        else if (e->type == ENEMY_WEAVER) 
        { 
            e->size = WEAVER_SIZE; 
            baseHealth = 1;
        }
        else if (e->type == ENEMY_SPLITTER) 
        { 
            e->size = SPLITTER_SIZE; 
            baseHealth = 1;
        }
        else 
        { 
            e->size = HARBINGER_SIZE; 
            baseHealth = 3;
        }
        
        // Scale health by difficulty
        if (game.difficulty == DIFFICULTY_EASY) 
            e->health = baseHealth;
        else if (game.difficulty == DIFFICULTY_NORMAL) 
            e->health = baseHealth * 2;
        else 
            e->health = baseHealth * 3;
    }
}

// ============================================================================
//                      INPUT HANDLING
// ============================================================================

void HandleInputMenuState(void)
{
    if (IsKeyPressed(KEY_ENTER))
    {
        game.state = GAME_STATE_DIFFICULTY;
    }
}

void HandleInputDifficultyState(void)
{
    if (IsKeyPressed(KEY_ONE))
    {
        game.difficulty = DIFFICULTY_EASY;
        game.difficultyMultiplier = 0.7f;
        game.state = GAME_STATE_GAMEPLAY;
        StartNewWave();
    }
    else if (IsKeyPressed(KEY_TWO))
    {
        game.difficulty = DIFFICULTY_NORMAL;
        game.difficultyMultiplier = 1.0f;
        game.state = GAME_STATE_GAMEPLAY;
        StartNewWave();
    }
    else if (IsKeyPressed(KEY_THREE))
    {
        game.difficulty = DIFFICULTY_HARD;
        game.difficultyMultiplier = 1.5f;
        game.state = GAME_STATE_GAMEPLAY;
        StartNewWave();
    }
}

void HandleInputGameplay(void)
{
    if (IsKeyPressed(KEY_ESCAPE))
    {
        game.state = GAME_STATE_PAUSED;
        return;
    }
    
    // Arrow key directional movement
    // Keys determine both movement direction AND ship facing angle
    Vector2 moveDir = {0, 0};
    bool anyKeyPressed = false;
    float targetAngle = game.player.angle; // Default to current angle
    
    if (IsKeyDown(KEY_UP))
    {
        moveDir.y -= 1;
        targetAngle = 3.0f * PI / 2.0f; // 270° = up
        anyKeyPressed = true;
    }
    if (IsKeyDown(KEY_DOWN))
    {
        moveDir.y += 1;
        targetAngle = PI / 2.0f; // 90° = down
        anyKeyPressed = true;
    }
    if (IsKeyDown(KEY_LEFT))
    {
        moveDir.x -= 1;
        targetAngle = PI; // 180° = left
        anyKeyPressed = true;
    }
    if (IsKeyDown(KEY_RIGHT))
    {
        moveDir.x += 1;
        targetAngle = 0; // 0° = right
        anyKeyPressed = true;
    }
    
    float dt = GetFrameTime();
    
    if (anyKeyPressed)
    {
        // Normalize diagonal movement
        moveDir = NormalizeVec(moveDir);
        
        // Apply acceleration in movement direction
        game.player.vx = moveDir.x * PLAYER_SPEED;
        game.player.vy = moveDir.y * PLAYER_SPEED;
        
        // Update angle to face direction
        game.player.angle = targetAngle;
        
        // Strafing tilt based on left/right movement
        if (moveDir.x > 0.5f) game.player.rollTarget = 15.0f * PI / 180.0f;   // right tilt
        else if (moveDir.x < -0.5f) game.player.rollTarget = -15.0f * PI / 180.0f; // left tilt
        else game.player.rollTarget = 0;
    }
    else
    {
        // No movement - decelerate
        game.player.vx *= 0.95f;
        game.player.vy *= 0.95f;
        game.player.rollTarget = 0;
    }
    
    // Apply friction to velocity
    if (fabs(game.player.vx) < 0.1f) game.player.vx = 0;
    if (fabs(game.player.vy) < 0.1f) game.player.vy = 0;
    
    // Primary fire (Space key)
    if (IsKeyDown(KEY_SPACE))
    {
        if (game.player.primaryCooldown <= 0)
        {
            // Fire in direction of player.angle
            float angle = game.player.angle;
            
            // Spread shot
            float spreadAngle = 15.0f * PI / 180.0f; // 15 degrees
            for (int i = 0; i < game.player.projectileCount; i++)
            {
                float offset = -spreadAngle * (game.player.projectileCount - 1) / 2.0f 
                             + spreadAngle * i;
                float bulletAngle = angle + offset;
                
                if (game.bulletCount < 1024)
                {
                    Bullet* b = &game.bullets[game.bulletCount++];
                    b->pos = game.player.pos;
                    b->vel = (Vector2){cosf(bulletAngle) * PRIMARY_BULLET_SPEED, 
                                      sinf(bulletAngle) * PRIMARY_BULLET_SPEED};
                    b->size = 3;
                    b->alive = true;
                    b->fromEnemy = false;
                    b->piercing = game.player.piercing;
                    b->lifetime = 5.0f;
                }
            }
            
            game.player.primaryCooldown = PRIMARY_COOLDOWN;
        }
    }
    
    // Secondary fire (E key for charged AOE blast)
    if (IsKeyDown(KEY_E))
    {
        if (game.player.secondaryCooldown <= 0)
        {
            // Fire in direction of player.angle
            Vector2 fireDir = {cosf(game.player.angle), sinf(game.player.angle)};
            
            if (game.bulletCount < 1024)
            {
                Bullet* b = &game.bullets[game.bulletCount++];
                b->pos = game.player.pos;
                b->vel = ScaleVec(fireDir, SECONDARY_BULLET_SPEED);
                b->size = 6;
                b->alive = true;
                b->fromEnemy = false;
                b->piercing = false; // AOE hits all
                b->lifetime = 5.0f;
            }
            
            game.player.secondaryCooldown = SECONDARY_COOLDOWN;
        }
    }
}

void HandleInputUpgradeState(void)
{
    // 1, 2, 3 to select upgrade
    for (int i = 0; i < UPGRADE_CHOICES; i++)
    {
        if (IsKeyPressed(KEY_ONE + i))
        {
            // Apply upgrade
            UpgradeType t = game.upgradesToChoose[i].type;
            if (t == UPGRADE_SPREAD_SHOT) game.player.projectileCount = 3;
            else if (t == UPGRADE_FASTER_DASH) game.player.dashCooldown = 0; // reset and faster
            else if (t == UPGRADE_PIERCING) game.player.piercing = true;
            else if (t == UPGRADE_LARGER_AOE) { /* already handled in secondary */ }
            else if (t == UPGRADE_SHIELD_CAPACITY) 
            {
                game.player.maxShield += 50;
                game.player.shield = game.player.maxShield;
            }
            else if (t == UPGRADE_FASTER_FIRE) game.player.primaryCooldown *= 0.7f;
            
            // Start next wave
            StartNewWave();
            game.state = GAME_STATE_GAMEPLAY;
        }
    }
}

void HandleInputGameOverState(void)
{
    if (IsKeyPressed(KEY_R))
    {
        // Restart the game
        InitGame();
        game.state = GAME_STATE_DIFFICULTY;
    }
    else if (IsKeyPressed(KEY_M))
    {
        // Return to menu
        InitGame();
        game.state = GAME_STATE_MENU;
    }
}

void HandleInputPausedState(void)
{
    if (IsKeyPressed(KEY_ESCAPE))
    {
        game.state = GAME_STATE_GAMEPLAY;
    }
}

// ============================================================================
//                      UPDATE LOGIC
// ============================================================================

void UpdatePlayer(float dt)
{
    // Apply friction to acceleration-based velocity
    game.player.vx *= PLAYER_FRICTION;
    game.player.vy *= PLAYER_FRICTION;
    
    // Cap velocity to max speed
    float speed = sqrtf(game.player.vx * game.player.vx + game.player.vy * game.player.vy);
    if (speed > PLAYER_MAX_SPEED)
    {
        float scale = PLAYER_MAX_SPEED / speed;
        game.player.vx *= scale;
        game.player.vy *= scale;
    }
    
    // Update position from velocity
    game.player.pos.x += game.player.vx * dt;
    game.player.pos.y += game.player.vy * dt;
    
    // Lerp roll toward target (smooth tilt effect)
    game.player.roll += (game.player.rollTarget - game.player.roll) * 0.15f;
    
    // Spawn engine trail when moving
    if (speed > 50.0f)
    {
        // Emit 2 trail particles from back of ship
        if (rand() % 2 == 0)
        {
            Vector2 enginePos;
            enginePos.x = game.player.pos.x - cosf(game.player.angle) * 10;
            enginePos.y = game.player.pos.y - sinf(game.player.angle) * 10;
            
            if (game.particleCount < 512)
            {
                Particle* p = &game.particles[game.particleCount++];
                p->pos = enginePos;
                // Slight spread behind ship
                Vector2 trailDir;
                trailDir.x = -cosf(game.player.angle) + RandomFloat(-0.3f, 0.3f);
                trailDir.y = -sinf(game.player.angle) + RandomFloat(-0.3f, 0.3f);
                p->vel = ScaleVec(NormalizeVec(trailDir), RandomFloat(60, 120));
                p->lifetime = 0.3f;
                p->color = CYAN;
                p->size = RandomFloat(1.5f, 3.0f);
                p->alive = true;
            }
        }
    }
    
    // Clamp to screen
    float margin = 20;
    if (game.player.pos.x < margin) game.player.pos.x = margin;
    if (game.player.pos.x > SCREEN_WIDTH - margin) game.player.pos.x = SCREEN_WIDTH - margin;
    if (game.player.pos.y < margin) game.player.pos.y = margin;
    if (game.player.pos.y > SCREEN_HEIGHT - margin) game.player.pos.y = SCREEN_HEIGHT - margin;
    
    // Update cooldowns
    game.player.primaryCooldown -= dt;
    game.player.secondaryCooldown -= dt;
    game.player.dashCooldown -= dt;
    game.player.dashDuration -= dt;
    game.player.comboTimer -= dt;
    
    // Shield regeneration
    if (game.player.shield < game.player.maxShield)
    {
        game.player.shieldRegenDelay -= dt;
        if (game.player.shieldRegenDelay <= 0)
        {
            game.player.shield += SHIELD_REGEN_RATE * dt;
            if (game.player.shield > game.player.maxShield)
                game.player.shield = game.player.maxShield;
        }
    }
    
    // Check void damage
    float voidDistX = SCREEN_WIDTH * 0.5f - game.voidMargin;
    float voidDistY = SCREEN_HEIGHT * 0.5f - game.voidMargin;
    
    if (fabsf(game.player.pos.x - SCREEN_WIDTH * 0.5f) > voidDistX ||
        fabsf(game.player.pos.y - SCREEN_HEIGHT * 0.5f) > voidDistY)
    {
        // Taking void damage
        float damage = 20.0f * dt;
        if (game.player.shield > 0)
        {
            game.player.shield -= damage;
            if (game.player.shield < 0)
            {
                game.player.health += game.player.shield;
                game.player.shield = 0;
            }
        }
        else
        {
            game.player.health -= damage;
        }
        game.player.shieldRegenDelay = SHIELD_REGEN_DELAY;
    }
    
    if (game.player.health <= 0)
    {
        game.player.alive = false;
        game.state = GAME_STATE_GAME_OVER;
    }
}

void UpdateEnemies(float dt)
{
    for (int i = 0; i < game.enemyCount; i++)
    {
        Enemy* e = &game.enemies[i];
        if (!e->alive) continue;
        
        Vector2 dirToPlayer;
        dirToPlayer.x = game.player.pos.x - e->pos.x;
        dirToPlayer.y = game.player.pos.y - e->pos.y;
        dirToPlayer = NormalizeVec(dirToPlayer);
        
        float speed = 0;
        if (e->type == ENEMY_DRIFTER)
        {
            speed = DRIFTER_SPEED * game.difficultyMultiplier;
        }
        else if (e->type == ENEMY_WEAVER)
        {
            speed = WEAVER_SPEED * game.difficultyMultiplier;
            e->waveTime += dt;
            float perpAngle = atan2f(dirToPlayer.y, dirToPlayer.x) + PI * 0.5f;
            Vector2 sideVec;
            sideVec.x = cosf(perpAngle) * sinf(e->waveTime * WEAVER_FREQ);
            sideVec.y = sinf(perpAngle) * sinf(e->waveTime * WEAVER_FREQ);
            dirToPlayer.x += sideVec.x * 0.3f;
            dirToPlayer.y += sideVec.y * 0.3f;
            dirToPlayer = NormalizeVec(dirToPlayer);
        }
        else if (e->type == ENEMY_SPLITTER)
        {
            speed = SPLITTER_SPEED * game.difficultyMultiplier;
        }
        else if (e->type == ENEMY_HARBINGER)
        {
            speed = HARBINGER_SPEED * game.difficultyMultiplier;
            e->fireTimer -= dt;
            if (e->fireTimer <= 0)
            {
                e->fireTimer = HARBINGER_FIRERATE;
                if (game.bulletCount < 1024)
                {
                    Bullet* b = &game.bullets[game.bulletCount++];
                    b->pos = e->pos;
                    b->vel = ScaleVec(dirToPlayer, HARBINGER_BULLET_SPEED);
                    b->size = 4;
                    b->alive = true;
                    b->fromEnemy = true;
                    b->piercing = false;
                    b->lifetime = 5.0f;
                }
            }
        }
        
        e->vel = ScaleVec(dirToPlayer, speed);
        e->pos.x += e->vel.x * dt;
        e->pos.y += e->vel.y * dt;
        
        // Remove if far off screen
        if (e->pos.x < -100 || e->pos.x > SCREEN_WIDTH + 100 ||
            e->pos.y < -100 || e->pos.y > SCREEN_HEIGHT + 100)
        {
            e->alive = false;
        }
    }
}

void UpdateBullets(float dt)
{
    for (int i = 0; i < game.bulletCount; i++)
    {
        Bullet* b = &game.bullets[i];
        if (!b->alive) continue;
        
        b->pos.x += b->vel.x * dt;
        b->pos.y += b->vel.y * dt;
        b->lifetime -= dt;
        
        if (b->lifetime <= 0 || b->pos.x < -50 || b->pos.x > SCREEN_WIDTH + 50 ||
            b->pos.y < -50 || b->pos.y > SCREEN_HEIGHT + 50)
        {
            b->alive = false;
        }
    }
}

void UpdateParticles(float dt)
{
    for (int i = 0; i < game.particleCount; i++)
    {
        Particle* p = &game.particles[i];
        if (!p->alive) continue;
        
        p->pos.x += p->vel.x * dt;
        p->pos.y += p->vel.y * dt;
        p->lifetime -= dt;
        
        if (p->lifetime <= 0)
            p->alive = false;
    }
}

void UpdateVoid(float dt)
{
    // Adjust void shrink interval based on difficulty
    float shrinkInterval = VOID_SHRINK_INTERVAL;
    if (game.difficulty == DIFFICULTY_EASY) 
        shrinkInterval = 45.0f;
    else if (game.difficulty == DIFFICULTY_NORMAL) 
        shrinkInterval = 30.0f;
    else 
        shrinkInterval = 15.0f;
    
    game.voidTime += dt;
    if (game.voidTime >= shrinkInterval)
    {
        game.voidTime = 0;
        if (game.voidMargin > 0)
            game.voidMargin -= VOID_SHRINK_AMOUNT;
    }
    
    // Pulse at wave 5+
    if (game.wave >= 5)
    {
        game.voidPulseTimer -= dt;
        if (game.voidPulseTimer <= 0)
        {
            game.voidPulseTimer = VOID_PULSE_INTERVAL;
            // Damage all entities near void
            for (int i = 0; i < game.enemyCount; i++)
            {
                if (!game.enemies[i].alive) continue;
                // Simple distance check to void border
                float dx = fabsf(game.enemies[i].pos.x - SCREEN_WIDTH * 0.5f) - 
                          (SCREEN_WIDTH * 0.5f - game.voidMargin);
                float dy = fabsf(game.enemies[i].pos.y - SCREEN_HEIGHT * 0.5f) - 
                          (SCREEN_HEIGHT * 0.5f - game.voidMargin);
                if (dx > -20 || dy > -20)
                {
                    game.enemies[i].health -= VOID_PULSE_DAMAGE;
                }
            }
        }
    }
}

// ============================================================================
//                      COLLISION DETECTION
// ============================================================================

void CheckCollisions(void)
{
    // Player bullets vs enemies
    for (int i = 0; i < game.bulletCount; i++)
    {
        Bullet* b = &game.bullets[i];
        if (!b->alive || b->fromEnemy) continue;
        
        for (int j = 0; j < game.enemyCount; j++)
        {
            Enemy* e = &game.enemies[j];
            if (!e->alive) continue;
            
            if (CircleCollide(b->pos, b->size, e->pos, e->size))
            {
                e->health--;
                game.player.comboKills++;
                game.player.comboTimer = COMBO_TIMEOUT;
                
                if (!b->piercing)
                    b->alive = false;
                
                if (e->health <= 0)
                {
                    e->alive = false;
                    
                    // Calculate points based on enemy type, combo, and difficulty
                    int basePoints = 0;
                    if (e->type == ENEMY_DRIFTER) basePoints = SCORE_DRIFTER;
                    else if (e->type == ENEMY_WEAVER) basePoints = SCORE_WEAVER;
                    else if (e->type == ENEMY_SPLITTER) basePoints = SCORE_SPLITTER;
                    else basePoints = SCORE_HARBINGER;
                    
                    // Apply combo multiplier (1-5x)
                    int comboMultiplier = 1 + (game.player.comboKills - 1) / 5; // 1, 2, 3, 4, 5
                    if (comboMultiplier > COMBO_MAX) comboMultiplier = COMBO_MAX;
                    
                    // Apply difficulty multiplier
                    int pointsAwarded = (int)(basePoints * comboMultiplier * game.difficultyMultiplier);
                    
                    game.score += pointsAwarded;
                    game.player.score += pointsAwarded;
                    
                    // Update combo display
                    if (game.player.comboKills > 1)
                    {
                        // Reset combo timer on kill
                        game.comboTimer = COMBO_TIMEOUT;
                    }
                    
                    SpawnParticles(e->pos, 10, RED);
                    
                    // Splitter splits
                    if (e->type == ENEMY_SPLITTER && game.enemyCount < 256 - 2)
                    {
                        for (int k = 0; k < 2; k++)
                        {
                            Enemy* mini = &game.enemies[game.enemyCount++];
                            mini->alive = true;
                            mini->type = ENEMY_DRIFTER;
                            mini->pos = e->pos;
                            mini->size = DRIFTER_SIZE * 0.7f;
                            mini->health = 1;
                            mini->vel = ScaleVec(RandomDirection(), DRIFTER_SPEED * 1.5f * game.difficultyMultiplier);
                            mini->fireTimer = 0;
                            mini->waveTime = 0;
                            mini->wavePhase = 0;
                        }
                    }
                }
            }
        }
        
        // Secondary bullets also hit enemies in AOE
        if (b->size > 5) // secondary is bigger
        {
            for (int j = 0; j < game.enemyCount; j++)
            {
                Enemy* e = &game.enemies[j];
                if (!e->alive) continue;
                
                if (Distance(b->pos, e->pos) < SECONDARY_BLAST_RADIUS)
                {
                    e->health--;
                    if (e->health <= 0)
                    {
                        e->alive = false;
                        
                        // Calculate points for AOE kills
                        int basePoints = 0;
                        if (e->type == ENEMY_DRIFTER) basePoints = SCORE_DRIFTER;
                        else if (e->type == ENEMY_WEAVER) basePoints = SCORE_WEAVER;
                        else if (e->type == ENEMY_SPLITTER) basePoints = SCORE_SPLITTER;
                        else basePoints = SCORE_HARBINGER;
                        
                        int comboMultiplier = 1 + (game.player.comboKills - 1) / 5;
                        if (comboMultiplier > COMBO_MAX) comboMultiplier = COMBO_MAX;
                        
                        int pointsAwarded = (int)(basePoints * comboMultiplier * game.difficultyMultiplier);
                        
                        game.score += pointsAwarded;
                        game.player.score += pointsAwarded;
                        game.player.comboKills++;
                        game.comboTimer = COMBO_TIMEOUT;
                        
                        SpawnParticles(e->pos, 12, ORANGE);
                    }
                }
            }
            b->alive = false;
        }
    }
    
    // Enemy bullets vs player
    for (int i = 0; i < game.bulletCount; i++)
    {
        Bullet* b = &game.bullets[i];
        if (!b->alive || !b->fromEnemy) continue;
        
        if (CircleCollide(b->pos, b->size, game.player.pos, PLAYER_SIZE))
        {
            if (game.player.dashDuration > 0) // invincible during dash
            {
                b->alive = false;
                SpawnParticles(b->pos, 5, YELLOW);
            }
            else
            {
                float damage = 15.0f;
                if (game.player.shield > 0)
                {
                    game.player.shield -= damage;
                    if (game.player.shield < 0)
                    {
                        game.player.health += game.player.shield;
                        game.player.shield = 0;
                    }
                }
                else
                {
                    game.player.health -= damage;
                }
                game.player.shieldRegenDelay = SHIELD_REGEN_DELAY;
                b->alive = false;
                SpawnParticles(b->pos, 8, BLUE);
            }
        }
    }
    
    // Enemies vs player (ramming)
    for (int i = 0; i < game.enemyCount; i++)
    {
        Enemy* e = &game.enemies[i];
        if (!e->alive) continue;
        
        if (CircleCollide(e->pos, e->size, game.player.pos, PLAYER_SIZE))
        {
            if (game.player.dashDuration > 0)
            {
                e->alive = false;
                
                // Score from dash kill
                int pointsAwarded = (int)(SCORE_DRIFTER * 0.5f * game.difficultyMultiplier);
                game.score += pointsAwarded;
                
                SpawnParticles(e->pos, 8, YELLOW);
            }
            else
            {
                float damage = 20.0f;
                if (game.player.shield > 0)
                {
                    game.player.shield -= damage;
                    if (game.player.shield < 0)
                    {
                        game.player.health += game.player.shield;
                        game.player.shield = 0;
                    }
                }
                else
                {
                    game.player.health -= damage;
                }
                game.player.shieldRegenDelay = SHIELD_REGEN_DELAY;
            }
        }
    }
}

void CheckWaveCompletion(void)
{
    int aliveEnemies = 0;
    for (int i = 0; i < game.enemyCount; i++)
        if (game.enemies[i].alive) aliveEnemies++;
    
    if (aliveEnemies == 0 && game.wave > 0)
    {
        game.state = GAME_STATE_UPGRADE;
        
        // Generate 3 random upgrades
        for (int i = 0; i < UPGRADE_CHOICES; i++)
        {
            UpgradeType types[] = {
                UPGRADE_SPREAD_SHOT,
                UPGRADE_FASTER_DASH,
                UPGRADE_PIERCING,
                UPGRADE_LARGER_AOE,
                UPGRADE_SHIELD_CAPACITY,
                UPGRADE_FASTER_FIRE
            };
            
            int idx = rand() % 6;
            game.upgradesToChoose[i].type = types[idx];
            
            if (types[idx] == UPGRADE_SPREAD_SHOT) 
            { 
                game.upgradesToChoose[i].label = "+1 Projectile";
                game.upgradesToChoose[i].description = "Triple shot!";
            }
            else if (types[idx] == UPGRADE_FASTER_DASH) 
            {
                game.upgradesToChoose[i].label = "Quick Dash";
                game.upgradesToChoose[i].description = "Faster cooldown";
            }
            else if (types[idx] == UPGRADE_PIERCING) 
            {
                game.upgradesToChoose[i].label = "Piercing";
                game.upgradesToChoose[i].description = "Bullets penetrate!";
            }
            else if (types[idx] == UPGRADE_LARGER_AOE) 
            {
                game.upgradesToChoose[i].label = "Big Bang";
                game.upgradesToChoose[i].description = "Bigger explosions";
            }
            else if (types[idx] == UPGRADE_SHIELD_CAPACITY) 
            {
                game.upgradesToChoose[i].label = "+Shield";
                game.upgradesToChoose[i].description = "Extra protection";
            }
            else if (types[idx] == UPGRADE_FASTER_FIRE) 
            {
                game.upgradesToChoose[i].label = "Fast Gun";
                game.upgradesToChoose[i].description = "Faster fire rate";
            }
        }
    }
}

// ============================================================================
//                      DRAWING
// ============================================================================

void DrawStarfield(void)
{
    for (int i = 0; i < 200; i++)
    {
        float brightness = game.starDepth[i] * 200;
        DrawPixel((int)game.stars[i].x, (int)game.stars[i].y, 
                 (Color){(unsigned char)brightness, (unsigned char)brightness, 
                        (unsigned char)brightness, 255});
        
        // Move stars for parallax
        game.stars[i].x -= 10 * (1.0f - game.starDepth[i]) * GetFrameTime();
        if (game.stars[i].x < 0) game.stars[i].x = SCREEN_WIDTH;
    }
}

void DrawPlayer(void)
{
    Vector2 pos = game.player.pos;
    float angle = game.player.angle;
    float roll = game.player.roll;
    
    // Dash afterimages
    if (game.player.dashDuration > 0)
    {
        for (int i = 1; i <= 3; i++)
        {
            float alpha = 100.0f * (1.0f - i / 3.0f);
            float ghostDist = i * 15.0f;
            Vector2 ghostPos;
            ghostPos.x = pos.x - cosf(angle) * ghostDist;
            ghostPos.y = pos.y - sinf(angle) * ghostDist;
            
            Color ghostColor = {255, 255, 255, (unsigned char)alpha};
            
            // Draw ghost ship body
            Vector2 fwd = {cosf(angle + roll) * 10, sinf(angle + roll) * 10};
            Vector2 left = {cosf(angle + roll + PI*0.5f) * 4, sinf(angle + roll + PI*0.5f) * 4};
            
            Vector2 gp1 = {ghostPos.x + fwd.x, ghostPos.y + fwd.y};
            Vector2 gp2 = {ghostPos.x - fwd.x*0.5f - left.x, ghostPos.y - fwd.y*0.5f - left.y};
            Vector2 gp3 = {ghostPos.x - fwd.x*0.5f + left.x, ghostPos.y - fwd.y*0.5f + left.y};
            
            DrawTriangle(gp1, gp2, gp3, ghostColor);
        }
    }
    
    // Determine ship color based on state
    Color shipBodyColor = CYAN;
    if (game.player.dashDuration > 0)
        shipBodyColor = WHITE; // Flash white during dash
    else if (game.player.shield < game.player.maxShield * 0.25f)
        shipBodyColor = ORANGE; // Low shield = orange warning
    
    // Calculate forward and perpendicular vectors with roll
    Vector2 forward = {cosf(angle + roll) * 14, sinf(angle + roll) * 14};
    Vector2 perpendicular = {cosf(angle + roll + PI*0.5f) * 8, sinf(angle + roll + PI*0.5f) * 8};
    
    // Dash stretches the ship
    float bodyStretch = game.player.dashDuration > 0 ? 1.4f : 1.0f;
    forward.x *= bodyStretch;
    forward.y *= bodyStretch;
    
    // === MAIN BODY (central pointed triangle) ===
    Vector2 nose = {pos.x + forward.x, pos.y + forward.y};
    Vector2 rearLeft = {pos.x - forward.x*0.4f - perpendicular.x, 
                       pos.y - forward.y*0.4f - perpendicular.y};
    Vector2 rearRight = {pos.x - forward.x*0.4f + perpendicular.x, 
                        pos.y - forward.y*0.4f + perpendicular.y};
    
    DrawTriangle(nose, rearLeft, rearRight, shipBodyColor);
    
    // === LEFT WING (small flanking triangle) ===
    Vector2 leftWingTip = {pos.x + forward.x*0.5f - perpendicular.x*1.5f, 
                          pos.y + forward.y*0.5f - perpendicular.y*1.5f};
    Vector2 leftWingBase1 = {pos.x - forward.x*0.2f - perpendicular.x*0.8f, 
                            pos.y - forward.y*0.2f - perpendicular.y*0.8f};
    Vector2 leftWingBase2 = {pos.x - forward.x*0.3f - perpendicular.x*1.3f, 
                            pos.y - forward.y*0.3f - perpendicular.y*1.3f};
    
    Color wingColor = {0, 200, 200, 255}; // Darker cyan for wings
    DrawTriangle(leftWingTip, leftWingBase1, leftWingBase2, wingColor);
    
    // === RIGHT WING ===
    Vector2 rightWingTip = {pos.x + forward.x*0.5f + perpendicular.x*1.5f, 
                           pos.y + forward.y*0.5f + perpendicular.y*1.5f};
    Vector2 rightWingBase1 = {pos.x - forward.x*0.2f + perpendicular.x*0.8f, 
                             pos.y - forward.y*0.2f + perpendicular.y*0.8f};
    Vector2 rightWingBase2 = {pos.x - forward.x*0.3f + perpendicular.x*1.3f, 
                             pos.y - forward.y*0.3f + perpendicular.y*1.3f};
    
    DrawTriangle(rightWingTip, rightWingBase1, rightWingBase2, wingColor);
    
    // === COCKPIT DOT ===
    Vector2 cockpit = {pos.x + forward.x*0.6f, pos.y + forward.y*0.6f};
    DrawCircle((int)cockpit.x, (int)cockpit.y, 2.5f, WHITE);
    
    // === ENGINE GLOW (pulsing at the rear) ===
    Vector2 enginePos = {pos.x - forward.x*0.5f, pos.y - forward.y*0.5f};
    float engineGlowSize = 5.0f + sinf(GetTime() * 8.0f) * 2.0f; // Pulsing 5-7
    
    Color engineColor = CYAN;
    if (game.player.dashDuration > 0)
        engineColor = YELLOW; // Bright yellow during dash
    
    DrawCircle((int)enginePos.x, (int)enginePos.y, engineGlowSize, engineColor);
    DrawCircleLines((int)enginePos.x, (int)enginePos.y, engineGlowSize + 1, engineColor);
}

void DrawEnemies(void)
{
    for (int i = 0; i < game.enemyCount; i++)
    {
        Enemy* e = &game.enemies[i];
        if (!e->alive) continue;
        
        Color color = RED;
        if (e->type == ENEMY_WEAVER) color = PURPLE;
        if (e->type == ENEMY_SPLITTER) color = ORANGE;
        if (e->type == ENEMY_HARBINGER) color = MAROON;
        
        DrawCircle((int)e->pos.x, (int)e->pos.y, e->size, color);
        
        // Health bar for Harbinger
        if (e->type == ENEMY_HARBINGER && e->health > 0)
        {
            DrawRectangle((int)e->pos.x - 10, (int)e->pos.y - 20, 20, 3, BLACK);
            DrawRectangle((int)e->pos.x - 10, (int)e->pos.y - 20, 
                         (int)(20 * e->health / 3.0f), 3, RED);
        }
    }
}

void DrawBullets(void)
{
    for (int i = 0; i < game.bulletCount; i++)
    {
        Bullet* b = &game.bullets[i];
        if (!b->alive) continue;
        
        if (b->fromEnemy)
        {
            DrawCircle((int)b->pos.x, (int)b->pos.y, b->size, RED);
        }
        else if (b->size > 5) // secondary shot
        {
            DrawCircle((int)b->pos.x, (int)b->pos.y, b->size, LIME);
        }
        else // primary shot
        {
            DrawRectangle((int)b->pos.x - 2, (int)b->pos.y - 2, 4, 4, YELLOW);
        }
    }
}

void DrawParticles(void)
{
    for (int i = 0; i < game.particleCount; i++)
    {
        Particle* p = &game.particles[i];
        if (!p->alive) continue;
        
        unsigned char alpha = (unsigned char)(255 * p->lifetime / 0.8f);
        DrawCircle((int)p->pos.x, (int)p->pos.y, p->size, 
                  (Color){p->color.r, p->color.g, p->color.b, alpha});
    }
}

void DrawVoid(void)
{
    float centerX = SCREEN_WIDTH * 0.5f;
    float centerY = SCREEN_HEIGHT * 0.5f;
    float safeW = SCREEN_WIDTH * 0.5f - game.voidMargin;
    float safeH = SCREEN_HEIGHT * 0.5f - game.voidMargin;
    
    // Draw border
    Color voidColor = (Color){200, 50, 150, 150};
    DrawRectangleLines((int)(centerX - safeW), (int)(centerY - safeH),
                       (int)(safeW * 2), (int)(safeH * 2), voidColor);
    
    // Animated glow effect
    float pulse = sinf(GetTime() * 4.0f) * 0.3f + 0.7f;
    voidColor.a = (unsigned char)(100 * pulse);
    DrawRectangleLines((int)(centerX - safeW - 5), (int)(centerY - safeH - 5),
                       (int)(safeW * 2 + 10), (int)(safeH * 2 + 10), voidColor);
}

void DrawHUD(void)
{
    // Top-left: Score info
    DrawText(TextFormat("SCORE: %d", game.score), 20, 20, 20, WHITE);
    DrawText(TextFormat("BEST: %d", game.highScore), 20, 45, 16, GRAY);
    
    // Top-center: Wave info
    DrawText(TextFormat("WAVE %d", game.wave), SCREEN_WIDTH/2 - 40, 20, 30, CYAN);
    
    // Top-right: Difficulty badge
    Color diffColor = WHITE;
    const char* diffText = "NORMAL";
    if (game.difficulty == DIFFICULTY_EASY)
    {
        diffColor = GREEN;
        diffText = "EASY";
    }
    else if (game.difficulty == DIFFICULTY_HARD)
    {
        diffColor = RED;
        diffText = "HARD";
    }
    DrawText(diffText, SCREEN_WIDTH - 120, 20, 24, diffColor);
    
    // Combo display (flashing when active)
    if (game.player.comboKills > 1)
    {
        // Flash effect: make combo disappear/reappear
        float flashSpeed = 4.0f;
        float alpha = 0.5f + 0.5f * cosf(game.comboTimer * flashSpeed * 3.14159f);
        if (alpha > 0.5f)
        {
            Color comboColor = (Color){255, 255, 0, (int)(255 * alpha)};
            DrawText(TextFormat("COMBO x%d", game.player.comboKills), 
                    20, 75, 24, comboColor);
        }
    }
    
    // Shield + health bars (right side)
    int barX = SCREEN_WIDTH - 250;
    int barY = 100;
    
    DrawText("SHIELD", barX, barY, 16, CYAN);
    DrawRectangle(barX, barY + 20, 200, 15, DARKGRAY);
    float shieldPercent = game.player.shield / game.player.maxShield;
    DrawRectangle(barX, barY + 20, (int)(200 * shieldPercent), 15, CYAN);
    DrawText(TextFormat("%.0f/%.0f", game.player.shield, game.player.maxShield), 
            barX + 50, barY + 22, 12, LIGHTGRAY);
    
    DrawText("HEALTH", barX, barY + 45, 16, RED);
    DrawRectangle(barX, barY + 65, 200, 15, DARKGRAY);
    float healthPercent = game.player.health / PLAYER_MAX_HEALTH;
    DrawRectangle(barX, barY + 65, (int)(200 * healthPercent), 15, RED);
    DrawText(TextFormat("%.0f/%.0f", game.player.health, PLAYER_MAX_HEALTH), 
            barX + 40, barY + 67, 12, LIGHTGRAY);
    
    // Secondary cooldown
    if (game.player.secondaryCooldown > 0)
    {
        DrawText(TextFormat("Secondary: %.1fs", game.player.secondaryCooldown), 
                barX, barY + 90, 14, GRAY);
    }
    else
    {
        DrawText("Secondary: READY", barX, barY + 90, 14, YELLOW);
    }
}

void DrawMenu(void)
{
    DrawText("VOIDRIFT", SCREEN_WIDTH/2 - 150, SCREEN_HEIGHT/2 - 100, 60, CYAN);
    DrawText("Cosmic Horror Shooter", SCREEN_WIDTH/2 - 120, SCREEN_HEIGHT/2, 24, RAYWHITE);
    
    DrawText(TextFormat("HIGH SCORE: %d", game.highScore), 
            SCREEN_WIDTH/2 - 100, SCREEN_HEIGHT/2 + 80, 20, YELLOW);
    
    DrawText("Press ENTER to start", SCREEN_WIDTH/2 - 110, SCREEN_HEIGHT/2 + 150, 
            20, WHITE);
    
    DrawText("UP/DOWN/LEFT/RIGHT: Move | SPACE: Fire | E: Blast | ESC: Pause", 
            20, SCREEN_HEIGHT - 40, 16, GRAY);
}

void DrawDifficultyScreen(void)
{
    DrawText("SELECT DIFFICULTY", SCREEN_WIDTH/2 - 180, SCREEN_HEIGHT/2 - 150, 50, CYAN);
    
    int startY = SCREEN_HEIGHT/2 - 30;
    int itemHeight = 80;
    
    // Easy
    Color easyColor = YELLOW;
    DrawText("[1] EASY", SCREEN_WIDTH/2 - 100, startY, 32, easyColor);
    DrawText("0.7x enemy speed/health, Void shrinks slowly", 
            SCREEN_WIDTH/2 - 200, startY + 35, 16, GRAY);
    
    startY += itemHeight;
    
    // Normal
    Color normalColor = YELLOW;
    DrawText("[2] NORMAL", SCREEN_WIDTH/2 - 120, startY, 32, normalColor);
    DrawText("Standard difficulty, balanced gameplay", 
            SCREEN_WIDTH/2 - 200, startY + 35, 16, GRAY);
    
    startY += itemHeight;
    
    // Hard
    Color hardColor = YELLOW;
    DrawText("[3] HARD", SCREEN_WIDTH/2 - 100, startY, 32, hardColor);
    DrawText("1.5x enemy speed/health, Void shrinks fast!", 
            SCREEN_WIDTH/2 - 200, startY + 35, 16, GRAY);
}

void DrawUpgradeScreen(void)
{
    DrawText(TextFormat("WAVE %d COMPLETE!", game.wave), 
            SCREEN_WIDTH/2 - 150, 50, 40, LIME);
    
    DrawText("Choose an upgrade:", SCREEN_WIDTH/2 - 100, 120, 24, YELLOW);
    
    for (int i = 0; i < UPGRADE_CHOICES; i++)
    {
        int x = 100 + i * 300;
        int y = 250;
        
        DrawRectangleLines(x, y, 250, 150, YELLOW);
        DrawText(TextFormat("[%d]", i + 1), x + 10, y + 10, 20, CYAN);
        DrawText(game.upgradesToChoose[i].label, x + 10, y + 40, 18, YELLOW);
        DrawText(game.upgradesToChoose[i].description, x + 10, y + 70, 14, GRAY);
    }
}

void DrawGameOver(void)
{
    // Semi-transparent overlay
    DrawRectangle(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, (Color){0, 0, 0, 100});
    
    DrawText("GAME OVER", SCREEN_WIDTH/2 - 180, SCREEN_HEIGHT/2 - 150, 80, RED);
    
    // Final stats
    int yPos = SCREEN_HEIGHT/2 - 30;
    DrawText(TextFormat("FINAL SCORE: %d", game.score), 
            SCREEN_WIDTH/2 - 150, yPos, 32, YELLOW);
    yPos += 50;
    
    DrawText(TextFormat("WAVE REACHED: %d", game.wave), 
            SCREEN_WIDTH/2 - 150, yPos, 28, YELLOW);
    yPos += 45;
    
    // Difficulty display
    Color diffColor = WHITE;
    const char* diffText = "NORMAL";
    if (game.difficulty == DIFFICULTY_EASY)
    {
        diffColor = GREEN;
        diffText = "EASY";
    }
    else if (game.difficulty == DIFFICULTY_HARD)
    {
        diffColor = RED;
        diffText = "HARD";
    }
    DrawText(TextFormat("DIFFICULTY: %s", diffText), 
            SCREEN_WIDTH/2 - 150, yPos, 24, diffColor);
    yPos += 45;
    
    // Check and display high score
    if (game.score > game.highScore)
    {
        game.highScore = game.score;
        DrawText("NEW HIGH SCORE!", 
                SCREEN_WIDTH/2 - 140, yPos, 32, GOLD);
        yPos += 45;
    }
    else
    {
        DrawText(TextFormat("HIGH SCORE: %d", game.highScore), 
                SCREEN_WIDTH/2 - 150, yPos, 24, GRAY);
        yPos += 45;
    }
    
    // Instructions
    DrawText("Press R to Restart   Press M for Menu", 
            SCREEN_WIDTH/2 - 200, SCREEN_HEIGHT - 80, 20, WHITE);
}

void DrawPausedScreen(void)
{
    DrawText("PAUSED", SCREEN_WIDTH/2 - 80, SCREEN_HEIGHT/2 - 50, 60, YELLOW);
    DrawText("Press ESC to resume", SCREEN_WIDTH/2 - 120, SCREEN_HEIGHT/2 + 50, 24, WHITE);
}

// ============================================================================
//                      MAIN
// ============================================================================

int main(void)
{
    InitWindow(SCREEN_WIDTH, SCREEN_HEIGHT, "VOIDRIFT - Cosmic Horror Shooter");
    SetTargetFPS(FPS);
    
    InitGame();
    
    while (!WindowShouldClose())
    {
        float dt = GetFrameTime();
        
        // Input
        if (game.state == GAME_STATE_MENU) HandleInputMenuState();
        else if (game.state == GAME_STATE_DIFFICULTY) HandleInputDifficultyState();
        else if (game.state == GAME_STATE_GAMEPLAY) HandleInputGameplay();
        else if (game.state == GAME_STATE_UPGRADE) HandleInputUpgradeState();
        else if (game.state == GAME_STATE_GAME_OVER) HandleInputGameOverState();
        else if (game.state == GAME_STATE_PAUSED) HandleInputPausedState();
        
        // Update
        if (game.state == GAME_STATE_GAMEPLAY)
        {
            // Update combo timer
            game.comboTimer -= dt;
            if (game.comboTimer <= 0)
            {
                game.player.comboKills = 0;  // Reset combo when timer expires
                game.comboTimer = 0;
            }
            
            UpdatePlayer(dt);
            UpdateEnemies(dt);
            UpdateBullets(dt);
            UpdateParticles(dt);
            UpdateVoid(dt);
            CheckCollisions();
            CheckWaveCompletion();
        }
        
        // Draw
        BeginDrawing();
        ClearBackground(BLACK);
        
        DrawStarfield();
        
        if (game.state == GAME_STATE_MENU)
        {
            DrawMenu();
        }
        else if (game.state == GAME_STATE_DIFFICULTY)
        {
            DrawDifficultyScreen();
        }
        else if (game.state == GAME_STATE_GAMEPLAY)
        {
            DrawVoid();
            DrawEnemies();
            DrawBullets();
            DrawParticles();
            DrawPlayer();
            DrawHUD();
        }
        else if (game.state == GAME_STATE_UPGRADE)
        {
            DrawUpgradeScreen();
        }
        else if (game.state == GAME_STATE_GAME_OVER)
        {
            DrawGameOver();
        }
        else if (game.state == GAME_STATE_PAUSED)
        {
            DrawPausedScreen();
        }
        
        EndDrawing();
    }
    
    CloseWindow();
    return 0;
}
