#include "wasm4.h"
#include "snake.h"
#include <stdbool.h>
#include <stdint.h>

#define FPS 60
#define APPLE_SIZE 8
#define APPLE_SPEED 1
#define PHASE_DURATION_FRAMES ((uint16_t)(20 * FPS))
#define GROW_INTERVAL_FRAMES ((uint16_t)(4 * FPS))

#define ITEM_NONE 0
#define ITEM_SPEED 1
#define ITEM_SHIELD 2
#define ITEM_FREEZE 3

typedef struct {
    int16_t x;
    int16_t y;
    uint8_t type;
    bool active;
    uint16_t lifetime;
} Item;

typedef enum {
    STATE_TITLE,
    STATE_PHASE_START,
    STATE_PLAYING,
    STATE_GAME_OVER,
    STATE_PAUSED
} GameState;

static int16_t apple_x = 76;
static int16_t apple_y = 76;
static Snake snakes[3];
static uint8_t phase = 1;
static uint16_t phase_frames = 0;
static bool player_won = false;
static GameState state = STATE_TITLE;
static uint8_t previous_gamepad = 0;

static Item current_item;
static uint16_t item_spawn_timer = 0;
static bool has_shield = false;
static uint16_t speed_timer = 0;
static uint16_t freeze_timer = 0;
static uint16_t invincibility_timer = 0;

static uint32_t game_seed = 9876;
static uint32_t game_rand(void) {
    game_seed ^= game_seed << 13;
    game_seed ^= game_seed >> 17;
    game_seed ^= game_seed << 5;
    return game_seed;
}

static uint8_t active_snakes(void) {
    if (phase <= 2) return 1;
    if (phase <= 4) return 2;
    return 3;
}

static void reset_snakes(void) {
    uint8_t d1, d2, d3;
    switch (phase) {
        case 1: d1 = 16; d2 = 16; d3 = 16; break;
        case 2: d1 = 12; d2 = 12; d3 = 12; break;
        case 3: d1 = 16; d2 = 16; d3 = 16; break;
        case 4: d1 = 12; d2 = 12; d3 = 12; break;
        case 5: d1 = 16; d2 = 16; d3 = 16; break;
        case 6: d1 = 12; d2 = 12; d3 = 12; break;
        default: d1 = 12; d2 = 12; d3 = 12; break;
    }
    snake_init(&snakes[0], 2, 1, (Point){1, 0}, 3, d1, AI_CHASER);
    snake_init(&snakes[1], 17, 1, (Point){-1, 0}, 3, d2, AI_RANDOM);
    snake_init(&snakes[2], 2, 18, (Point){1, 0}, 3, d3, AI_RANDOM);
}

static bool is_portal_open(void) {
    if (phase < 3) return false;
    uint16_t seconds = phase_frames / FPS;
    if (phase == 3 || phase == 4) {
        return (seconds >= 4 && seconds < 7) || (seconds >= 13 && seconds < 16);
    } else {
        return (seconds >= 3 && seconds < 5) || (seconds >= 9 && seconds < 11) || (seconds >= 15 && seconds < 17);
    }
}

static void start_phase(void) {
    apple_x = 76;
    apple_y = 76;
    phase_frames = 0;
    
    current_item.active = false;
    item_spawn_timer = 0;
    has_shield = false;
    speed_timer = 0;
    freeze_timer = 0;
    invincibility_timer = 0;
    
    reset_snakes();
}

static void draw_background(void) {
    *DRAW_COLORS = 1;
    rect(0, 0, SCREEN_SIZE, SCREEN_SIZE);
}

static void draw_phase_label(void) {
    *DRAW_COLORS = 4;
    char phase_text[] = "PHASE 0";
    phase_text[6] = '0' + phase;
    text(phase_text, 52, 8);
}

static void draw_timer(void) {
    uint16_t seconds_left = (uint16_t)(20 - (phase_frames / FPS));
    char timer[] = "00s";
    if (seconds_left > 20) seconds_left = 0;
    timer[0] = (char)('0' + (seconds_left / 10));
    timer[1] = (char)('0' + (seconds_left % 10));
    *DRAW_COLORS = 4;
    text(timer, 128, 8);
}

static void draw_apple(void) {
    if (has_shield) {
        *DRAW_COLORS = 4;
        oval(apple_x - 2, apple_y - 2, APPLE_SIZE + 4, APPLE_SIZE + 4);
    }
    if (invincibility_timer > 0 && (phase_frames % 8 < 4)) {
        return; 
    }
    *DRAW_COLORS = 2;
    oval(apple_x, apple_y, APPLE_SIZE, APPLE_SIZE);
}

static void draw_portals(void) {
    if (is_portal_open()) {
        *DRAW_COLORS = 2;
        rect(0, 0, 4, SCREEN_SIZE);
        rect(SCREEN_SIZE - 4, 0, 4, SCREEN_SIZE);
    }
}

static void draw_item(void) {
    if (!current_item.active) return;
    
    if (current_item.type == ITEM_SPEED) {
        *DRAW_COLORS = 4;
        text("S", current_item.x, current_item.y);
    }
    else if (current_item.type == ITEM_SHIELD) {
        *DRAW_COLORS = 0x44;
        rect(current_item.x + 1, current_item.y + 1, 6, 4);
        hline(current_item.x + 2, current_item.y + 5, 4);
        hline(current_item.x + 3, current_item.y + 6, 2);
    }
    else if (current_item.type == ITEM_FREEZE) {
        *DRAW_COLORS = 4;
        text("*", current_item.x, current_item.y);
    }
}

static void draw_button_text(char letter, const char* msg, int32_t x, int32_t y) {
    *DRAW_COLORS = 4;
    rect(x - 4, y - 4, 16, 16);
    *DRAW_COLORS = 1;
    char btn[2] = {letter, '\0'};
    text(btn, x, y);
    *DRAW_COLORS = 4;
    text(msg, x + 18, y);
}

static void draw_title_screen(void) {
    draw_background();
    *DRAW_COLORS = 4;
    text("APPLE GAME", 40, 32);
    text("DODGE THE SNAKES", 16, 72);
    draw_button_text('X', "TO START", 40, 104);
}

static void draw_phase_start_screen(void) {
    draw_background();
    *DRAW_COLORS = 4;
    char phase_text[] = "PHASE 0";
    phase_text[6] = '0' + phase;
    text(phase_text, 52, 64);
    draw_button_text('X', "TO PLAY", 44, 88);
    draw_button_text('Z', "TO PAUSE", 40, 112);
}

static void draw_pause_screen(void) {
    draw_background();
    draw_phase_label();
    *DRAW_COLORS = 4;
    text("PAUSED", 56, 64);
    draw_button_text('Z', "TO RESUME", 36, 88);
}

static void draw_end_screen(void) {
    draw_background();
    *DRAW_COLORS = 4;
    if (player_won) {
        text("CONGRATULATIONS!", 16, 56);
        text("YOU WIN!", 48, 72);
    } else {
        text("GAME OVER", 44, 64);
    }
    draw_button_text('X', "TO RESTART", 32, 96);
}

static void move_apple(uint8_t gamepad) {
    bool portal_open = is_portal_open();
    uint8_t current_speed = (speed_timer > 0) ? APPLE_SPEED * 2 : APPLE_SPEED;

    if ((gamepad & BUTTON_LEFT) != 0) {
        apple_x -= current_speed;
        if (apple_x < 0) apple_x = portal_open ? SCREEN_SIZE - APPLE_SIZE : 0;
    }
    if ((gamepad & BUTTON_RIGHT) != 0) {
        apple_x += current_speed;
        if (apple_x > SCREEN_SIZE - APPLE_SIZE) apple_x = portal_open ? 0 : SCREEN_SIZE - APPLE_SIZE;
    }
    if ((gamepad & BUTTON_UP) != 0) {
        apple_y -= current_speed;
        if (apple_y < 0) apple_y = 0;
    }
    if ((gamepad & BUTTON_DOWN) != 0) {
        apple_y += current_speed;
        if (apple_y > SCREEN_SIZE - APPLE_SIZE) apple_y = SCREEN_SIZE - APPLE_SIZE;
    }
}

static void update_items(void) {
    if (speed_timer > 0) speed_timer--;
    if (freeze_timer > 0) freeze_timer--;
    if (invincibility_timer > 0) invincibility_timer--;

    if (phase >= 3) {
        if (!current_item.active) {
            item_spawn_timer++;
            if (item_spawn_timer > 3 * FPS) { 
                item_spawn_timer = 0;
                if (game_rand() % 100 < 50) { 
                    current_item.active = true;
                    current_item.x = (game_rand() % (SCREEN_SIZE - 24)) + 12;
                    current_item.y = (game_rand() % (SCREEN_SIZE - 24)) + 12;
                    current_item.lifetime = 6 * FPS; 
                    
                    uint8_t rand_type = game_rand() % 100;
                    if (phase == 6) {
                        if (rand_type < 33) current_item.type = ITEM_SPEED;
                        else if (rand_type < 66) current_item.type = ITEM_SHIELD;
                        else current_item.type = ITEM_FREEZE;
                    } else {
                        if (rand_type < 50) current_item.type = ITEM_SPEED;
                        else current_item.type = ITEM_SHIELD;
                    }
                }
            }
        } else {
            current_item.lifetime--;
            if (current_item.lifetime == 0) current_item.active = false;
            
            if (apple_x < current_item.x + 8 && apple_x + APPLE_SIZE > current_item.x &&
                apple_y < current_item.y + 8 && apple_y + APPLE_SIZE > current_item.y) {
                
                if (current_item.type == ITEM_SPEED) speed_timer = 5 * FPS;
                else if (current_item.type == ITEM_SHIELD) has_shield = true;
                else if (current_item.type == ITEM_FREEZE) freeze_timer = 3 * FPS;
                
                current_item.active = false;
            }
        }
    }
}

static void update_phase(void) {
    phase_frames++;

    if ((phase_frames % GROW_INTERVAL_FRAMES) == 0 && phase_frames < PHASE_DURATION_FRAMES) {
        uint8_t count = active_snakes();
        for (uint8_t i = 0; i < count; ++i) {
            snake_grow(&snakes[i]);
        }
    }

    if (phase_frames >= PHASE_DURATION_FRAMES) {
        if (phase < 6) {
            phase++;
            start_phase();
            state = STATE_PHASE_START;
        } else {
            player_won = true;
            state = STATE_GAME_OVER;
        }
    }
}

static void update_playing(uint8_t gamepad, bool pressed_pause) {
    if (pressed_pause) {
        state = STATE_PAUSED;
        return;
    }

    move_apple(gamepad);
    update_items();

    uint8_t count = active_snakes();
    
    if (freeze_timer == 0) {
        for (uint8_t i = 0; i < count; ++i) {
            snake_update(&snakes[i], apple_x, apple_y);
        }
    }

    if (invincibility_timer == 0) {
        for (uint8_t i = 0; i < count; ++i) {
            if (snake_hits_rect(&snakes[i], apple_x, apple_y, APPLE_SIZE, APPLE_SIZE)) {
                if (has_shield) {
                    has_shield = false;
                    invincibility_timer = 1 * FPS; 
                } else {
                    player_won = false;
                    state = STATE_GAME_OVER;
                }
            }
        }
    }

    if (state == STATE_PLAYING) {
        update_phase();
    }
}

static void draw_playing(void) {
    draw_background();
    draw_portals();
    draw_item();
    draw_phase_label();
    draw_timer();

    uint8_t count = active_snakes();
    bool is_frozen = (freeze_timer > 0);
    for (uint8_t i = 0; i < count; ++i) {
        snake_draw(&snakes[i], is_frozen);
    }
    draw_apple();
}

void start(void) {
    PALETTE[0] = 0xfcdeea;
    PALETTE[1] = 0xff4d6d;
    PALETTE[2] = 0x265935;
    PALETTE[3] = 0x012824;

    start_phase();
}

void update(void) {
    uint8_t gamepad = *GAMEPAD1;
    game_seed += gamepad; 

    bool pressed_x = (gamepad & BUTTON_1) != 0 && (previous_gamepad & BUTTON_1) == 0;
    bool pressed_pause = (gamepad & BUTTON_2) != 0 && (previous_gamepad & BUTTON_2) == 0;

    if (state == STATE_TITLE) {
        draw_title_screen();
        if (pressed_x) state = STATE_PHASE_START;
    } else if (state == STATE_PHASE_START) {
        draw_phase_start_screen();
        if (pressed_x) state = STATE_PLAYING;
    } else if (state == STATE_PLAYING) {
        update_playing(gamepad, pressed_pause);
        draw_playing();
    } else if (state == STATE_PAUSED) {
        draw_pause_screen();
        if (pressed_pause) state = STATE_PLAYING;
    } else if (state == STATE_GAME_OVER) {
        draw_end_screen();
        if (pressed_x) {
            phase = 1;
            player_won = false;
            start_phase();
            state = STATE_TITLE;
        }
    }

    previous_gamepad = gamepad;
}
