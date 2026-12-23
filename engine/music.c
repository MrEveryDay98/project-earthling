#include "music.h"

#include <gb/cgb.h>
#include <gb/hardware.h>

#include "pack.h"
#include "state.h"

// The music runs from the timer, which goes on while the display is off: 8192 /
// 136 = 60.2 Hz. (The source game ran at 60.1.) While the display is on, vertical
// blank sets the timer to end 1.4 ms later instead, so that the music never
// delays work that has to be done during the blank.
#define TIMER_START (uint8_t)(256 - 136)
#define TIMER_AFTER_VBLANK (uint8_t)(256 - 12)
// While an effect plays there is another interrupt halfway, just for effects: many of
// them slide in pitch 120 times a second.
#define TIMER_HALF (uint8_t)(256 - 68)

#define STOP 0x3F // the first number that is not a song
#define REST 0x7F
#define LENGTH 0x80 // up to 0xBF
#define INSTRUMENT 0xC0
#define LOOP 0xC1
#define NEXT 0xC2
#define GOTO 0xC3
#define END 0xC4
#define UNLESS 0xC5
#define KEEP 0x80
#define SILENT 0x08 // NRx2: volume 0 without switching the channel's DAC off
#define TRIGGER 0x80

typedef struct {
    uint8_t duty;   // triangle: frames until it stops, 0: from the length table
    uint8_t volume; // NRx2 for the first frame
    const uint8_t *envelope;     // NRx2 for each frame after it
    const uint8_t *const *bends; // by note
} instrument_t;

typedef struct {
    struct {
        uint8_t frames, gate;
    } lengths[64];
    uint8_t first, count;
    instrument_t none;
    const uint8_t *const *songs; // four streams each
    uint16_t frequencies[72];
    const uint8_t *hits[32];
} chunk_t;

// Every chunk fills its bank.
#define CHUNK ((const chunk_t *)0x4000)

typedef struct {
    uint8_t left; // frames until the next note
    uint8_t length;
    uint8_t gate; // triangle: frames each note sounds
    uint8_t passes;
    const uint8_t *next;
    const uint8_t *loop;
    const instrument_t *instrument;
} stream_t;

// start_effect() and step_effects() depend on this layout.
typedef struct {
    stream_t stream;
    volatile uint8_t *port; // NRx3, or in sink[] while an effect has the channel
    uint8_t volume; // NRx2 as last written
    uint8_t timer;  // triangle: frames until it stops; noise: until the next step
    uint8_t high;   // of the frequency as last written
    uint16_t frequency;
    const uint8_t *envelope; // noise: steps of the drum hit
    const uint8_t *bend;
    // An effect's steps of 4 bytes: half ticks, NRx2 (0: unchanged), NRx3, and NRx4
    // with the duty in bits 4-3. They end with a 0.
    const uint8_t *effect;
    uint8_t left; // half ticks until its next step, 0: no effect
} channel_t;

static channel_t channels[4];
static uint8_t sink[4]; // stands in for NRx1-NRx4
static volatile uint8_t requests[4]; // by kind of effect
static volatile uint8_t requested; // whether there are any
static uint8_t active;  // whether any channel has an effect
static uint8_t halfway; // the next interrupt is the one between two ticks
static uint8_t on_pulse; // the effect that started last on channel 1
static uint8_t random;
static asset_t sounds;
static volatile uint8_t song; // 0: none
static volatile uint8_t playing; // the interrupt leaves all state alone if 0
static uint8_t bank;

// Leaves out the channels that effects have.
static void silence(void) {
    channel_t *c;
    volatile uint8_t *port;
    for (c = channels; c != &channels[4]; c++) {
        port = c->port;
        port[-1] = SILENT; // turns channel 3 off too
        port[1] = TRIGGER;
    }
}

// Runs a channel's stream up to its next note and returns that. In assembly
// because SDCC's version was twice as large, and slower. It depends on the
// layout of stream_t and on lengths[] being at 0x4000. In C:
//
//     while ((op = *next++) >= LENGTH) {
//         if (op == INSTRUMENT) instrument = *next++, gate = 0;
//         else if (op == LOOP) passes = *next++, loop = next;
//         else if (op == NEXT) { if (--passes) next = loop; }
//         else if (op == GOTO) next = *next;
//         else if (op == UNLESS) { if (melodies & *next++) next += 2; else next = *next; }
//         else if (op == END) { playing = 0; return REST; }
//         else {
//             length = lengths[op & 63].frames;
//             gate = instrument->duty ? instrument->duty : lengths[op & 63].gate;
//         }
//     }
//     left = length;
//     return op;
static uint8_t advance(channel_t *c) __naked {
    c;
    __asm
        ; de = c throughout, bc = next
        ld   hl, #4
        add  hl, de
        ld   a, (hl+)
        ld   b, (hl)
        ld   c, a
    1$:
        ld   a, (bc)
        inc  bc
        bit  7, a
        jr   z, 6$
        sub  a, #0xC0
        jr   c, 5$
        jr   z, 2$
        dec  a
        jr   z, 3$
        dec  a
        jr   z, 4$
        dec  a
        jr   nz, 8$
   10$: ; GOTO
        ld   h, b
        ld   l, c
    9$:
        ld   a, (hl+)
        ld   b, (hl)
        ld   c, a
        jr   1$
    2$: ; INSTRUMENT
        ld   hl, #8
        add  hl, de
        ld   a, (bc)
        inc  bc
        ld   (hl+), a
        ld   a, (bc)
        inc  bc
        ld   (hl), a
        ld   hl, #2
        add  hl, de
        ld   (hl), #0
        jr   1$
    3$: ; LOOP
        ld   hl, #3
        add  hl, de
        ld   a, (bc)
        inc  bc
        ld   (hl), a
        ld   hl, #6
        add  hl, de
        ld   a, c
        ld   (hl+), a
        ld   (hl), b
        jr   1$
    4$: ; NEXT
        ld   hl, #3
        add  hl, de
        dec  (hl)
        jr   z, 1$
        ld   hl, #6
        add  hl, de
        jr   9$
   11$: ; UNLESS
        ld   hl, #_state + MELODY_FLAGS
        ld   a, (bc)
        inc  bc
        and  a, (hl)
        jr   z, 10$
        inc  bc
        inc  bc
        jr   1$
    5$: ; LENGTH
        push bc
        add  a, a
        res  7, a
        ld   c, a
        ld   b, #0x40
        ld   hl, #8
        add  hl, de
        ld   a, (hl+)
        ld   h, (hl)
        ld   l, a
        ld   a, (hl)        ; duty or gate of the instrument
        ld   h, d
        ld   l, e
        inc  hl
        push af
        ld   a, (bc)
        inc  bc
        ld   (hl+), a
        pop  af
        or   a, a
        jr   nz, 7$
        ld   a, (bc)
    7$:
        ld   (hl), a
        pop  bc
        jr   1$
    6$: ; a note
        ld   hl, #5
        add  hl, de
        ld   (hl), b
        dec  hl
        ld   (hl), c
        ld   c, a
        ld   h, d
        ld   l, e
        inc  hl
        ld   a, (hl-)
        ld   (hl), a
        ld   a, c
        ret
    8$: ; END
        dec  a
        jr   nz, 11$
        xor  a, a
        ld   (_playing), a
        ld   a, #REST
        ret
    __endasm;
}

static void set_frequency(channel_t *c, uint16_t frequency) {
    volatile uint8_t *port = c->port;
    c->high = frequency >> 8;
    *port++ = (uint8_t)frequency;
    *port = frequency >> 8;
}

static void start_note(channel_t *c, uint8_t note) {
    const uint8_t *const *bends = c->stream.instrument->bends;
    c->bend = bends ? bends[note] : 0;
    c->frequency = CHUNK->frequencies[note];
    set_frequency(c, c->frequency);
}

static void bend(channel_t *c) {
    const uint8_t *p = c->bend;
    uint8_t value;
    if (!p) return;
    value = *p++;
    if (value == KEEP) {
        p -= *p;
        value = *p++;
    }
    c->bend = p;
    set_frequency(c, c->frequency + (int8_t)value);
}

static void pulse(channel_t *c) {
    volatile uint8_t *port;
    const instrument_t *instrument;
    uint8_t note, volume;
    if (--c->stream.left) {
        bend(c);
        if (!c->envelope) return;
        volume = *c->envelope;
        if (volume) c->envelope++;
        else volume = c->envelope[-1]; // for the end of an effect
    } else {
        note = advance(c);
        c->envelope = c->bend = 0;
        volume = SILENT;
        if (note != REST) {
            start_note(c, note);
            instrument = c->stream.instrument;
            volume = instrument->volume;
            c->envelope = instrument->envelope;
        }
    }
    if (volume == c->volume) return;
    c->volume = volume;
    port = c->port;
    port[-2] = c->stream.instrument->duty;
    port[-1] = volume;
    port[1] = TRIGGER | c->high; // a new volume needs a restart
}

// Channel 3 never stops, so that the wave goes on smoothly between notes.
static void triangle(void) {
    channel_t *c = &channels[2];
    uint8_t note;
    if (--c->stream.left) {
        bend(c);
        if (c->timer && !--c->timer) c->port[-1] = 0;
        return;
    }
    note = advance(c);
    c->bend = 0;
    c->timer = 0;
    if (note != REST) {
        start_note(c, note);
        c->timer = c->stream.gate;
    }
    c->port[-1] = c->timer ? 0x20 : 0;
}

static void noise(void) {
    channel_t *c = &channels[3];
    volatile uint8_t *port;
    const uint8_t *step;
    if (!--c->stream.left) {
        c->envelope = CHUNK->hits[advance(c) & 31];
        c->timer = 1;
    }
    if (!c->timer || --c->timer) return;
    step = c->envelope;
    c->timer = *step++;
    if (!c->timer) return;
    port = c->port;
    *port = step[1];
    if (*step) {
        port[-1] = *step;
        port[1] = TRIGGER;
    }
    c->envelope = step + 2;
}

static void stop_effects(void) {
    channel_t *c = channels;
    volatile uint8_t *port;
    active = halfway = 0;
    for (port = &NR13_REG; port != &NR13_REG + 20; port += 5) {
        c->left = 0;
        c->port = port;
        c++;
    }
}

// Effects start with a table of 128 words, by sound. An effect is a list of: channel,
// number of versions less one, a word for each version. The list ends with 0xFF. Words
// are distances from their own second byte, 0: none. A version is taken at random.
static void start_effect(uint8_t sound) __naked {
    sound;
    __asm
        add  a, a
        ld   e, a
        ld   d, #0
        ld   hl, #_sounds + 4   ; data
        ld   a, (hl+)
        ld   h, (hl)
        ld   l, a
        add  hl, de
        ld   e, (hl)
        inc  hl
        ld   d, (hl)
        ld   a, d
        or   a, e
        ret  z
        add  hl, de
    1$:
        ld   a, (hl+)
        ld   b, a
        inc  a
        ret  z
        ld   c, (hl)
        inc  hl
        ld   a, (_random)       ; random = random * 5 + DIV
        ld   e, a
        add  a, a
        add  a, a
        add  a, e
        ld   e, a
        ldh  a, (_DIV_REG + 0)
        add  a, e
        ld   (_random), a
        push hl
        and  a, c
        add  a, a
        ld   e, a
        ld   d, #0
        add  hl, de
        ld   e, (hl)
        inc  hl
        ld   d, (hl)
        add  hl, de
        push hl
        ld   hl, #_channels + 10 ; port
        ld   de, #24            ; sizeof(channel_t)
        inc  b
        jr   3$
    2$:
        add  hl, de
    3$:
        dec  b
        jr   nz, 2$
        ld   (hl), #<(_sink + 2)
        inc  hl
        ld   (hl), #>(_sink + 2)
        ld   e, #10
        add  hl, de
        pop  de
        ld   (hl), e            ; effect
        inc  hl
        ld   (hl), d
        inc  hl
        ld   (hl), #1           ; left
        pop  hl
        inc  c                  ; b is 0
        add  hl, bc
        add  hl, bc
        jr   1$
    __endasm;
}

// At the end of an effect the music goes on: a pulse note at once if its instrument
// has an envelope, everything else with the next note.
static void step_effects(void) __naked {
    __asm
        xor  a, a
        ld   (_active), a
        ld   de, #_channels
        ld   c, #<(_NR13_REG)
    1$:
        ld   hl, #23            ; left
        add  hl, de
        ld   a, (hl)
        or   a, a
        jr   z, 4$
        ld   (_active), a
        dec  (hl)
        jr   nz, 4$
        dec  hl
        ld   a, (hl-)           ; effect
        ld   l, (hl)
        ld   h, a
        dec  c
        ld   a, (hl+)
        or   a, a
        jr   z, 3$
        ld   b, a
        ld   a, (hl+)
        or   a, a
        jr   z, 2$
        ldh  (c), a             ; NRx2
        ld   a, c
        sub  a, #<(_NR42_REG)
        jr   nz, 2$
        ; A restart makes the noise begin with long pulses, which would leave little
        ; of a low sound. This runs it through them at full speed, in 170 us.
        ldh  (_NR43_REG + 0), a
        ld   a, #TRIGGER
        ldh  (_NR44_REG + 0), a
        ld   a, #89
    5$:
        dec  a
        jr   nz, 5$
    2$:
        inc  c
        ld   a, (hl+)
        ldh  (c), a             ; NRx3
        inc  c
        ld   a, (hl+)
        ldh  (c), a             ; NRx4
        dec  c
        dec  c
        dec  c
        add  a, a
        add  a, a
        add  a, a
        ldh  (c), a             ; NRx1
        inc  c
        inc  c
        push bc
        ld   b, h
        ld   c, l
        ld   hl, #21            ; effect
        add  hl, de
        ld   a, c
        ld   (hl+), a
        ld   a, b
        ld   (hl+), a
        pop  bc
        ld   (hl), b            ; left
        jr   4$
    3$: ; the end
        ld   a, #SILENT
        ldh  (c), a
        inc  c
        inc  c
        ld   a, #TRIGGER
        ldh  (c), a
        dec  c
        ld   hl, #10
        add  hl, de
        ld   (hl), c            ; port
        inc  hl
        ld   (hl), #0xFF
        inc  hl
        ld   (hl), #SILENT      ; volume
        inc  hl
        ld   (hl), #0           ; timer
        inc  hl
        inc  hl
        ld   a, (hl+)           ; frequency
        ldh  (c), a
        inc  c
        ld   a, (hl-)
        ldh  (c), a
        dec  c
        dec  hl
        ld   (hl), a            ; high
    4$:
        ld   hl, #24            ; sizeof(channel_t)
        add  hl, de
        ld   d, h
        ld   e, l
        ld   a, c
        add  a, #5
        ld   c, a
        sub  a, #<(_NR13_REG + 20)
        jr   nz, 1$
        ret
    __endasm;
}

static void start_effects(void) {
    uint8_t i, sound;
    requested = 0;
    for (i = 0; i != 4; i++) {
        sound = requests[i];
        if (!sound) continue;
        requests[i] = 0;
        // An effect that ends in this tick does not block any more.
        if (sound > SOUND_PULSE && channels[0].left
            && (channels[0].left != 1 || *channels[0].effect)) {
            if (on_pulse < SOUND_PULSE) continue;
            // Healing is not cut short by letters and buttons, only held up.
            if (on_pulse == SOUND_PULSE + 7
                && (sound == SOUND_PULSE + 5 || sound == SOUND_PULSE + 14)) {
                channels[0].left += 2;
                continue;
            }
        }
        if (sound & SOUND_BOTH) on_pulse = sound;
        start_effect(sound);
    }
}

static void tick(void) {
    // SWITCH_ROM stores the number before it writes the bank register, so a
    // switch interrupted halfway still ends with the right bank.
    uint8_t mapped = _current_bank;
    uint8_t half = halfway;
    halfway = 0;
    if (requested | active) {
        SWITCH_ROM_MBC5(sounds.bank);
        if (requested && !half) start_effects();
        step_effects();
        if (!half) halfway = active;
        if (half | active) TIMA_REG = TIMER_HALF;
    }
    if (playing && !half) {
        SWITCH_ROM_MBC5(bank);
        pulse(&channels[0]);
        pulse(&channels[1]);
        triangle();
        noise();
        if (!playing) {
            stop_effects();
            silence();
            song = 0;
        }
    }
    SWITCH_ROM_MBC5(mapped);
}

static void follow_display(void) {
    halfway = 0;
    TIMA_REG = TIMER_AFTER_VBLANK;
}

void music_play(uint8_t number) {
    asset_t asset;
    channel_t *c;
    const uint8_t *const *stream;
    uint8_t i, mapped;

    if (!number || number == song) return;
    CRITICAL {
        playing = 0;
        if (number >= STOP) {
            stop_effects();
            number = 0;
        }
        silence();
    }
    song = number;
    mapped = _current_bank;
    for (i = 0; pack_find(ASSET_MUSIC, i, &asset); i++) {
        pack_map(&asset);
        number = song - CHUNK->first;
        if (number >= CHUNK->count) continue;
        bank = asset.bank;
        stream = CHUNK->songs + ((uint16_t)number << 2);
        for (c = channels; c != &channels[4]; c++) {
            c->stream.left = 1;
            c->volume = SILENT;
            c->stream.instrument = &CHUNK->none;
            c->stream.next = *stream++;
        }
        playing = 1;
        break;
    }
    SWITCH_ROM_MBC5(mapped);
}

void sound_play(uint8_t sound) {
    requests[sound >> 5] = sound;
    requested = 1;
}

void music_init(void) {
    pack_find(ASSET_SOUNDS, 0, &sounds);
    speaker_init();
    stop_effects();
    silence();
    CRITICAL {
        add_TIM(tick);
        add_VBL(follow_display);
    }
    TMA_REG = TIMER_START;
    TIMA_REG = TIMER_START;
    TAC_REG = TACF_START | TACF_4KHZ;
    set_interrupts(VBL_IFLAG | TIM_IFLAG);
}
