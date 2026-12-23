#include "music.h"

#include <gb/cgb.h>
#include <gb/hardware.h>

#include "pack.h"

// The music runs from the timer, which goes on while the display is off: 8192 /
// 136 = 60.2 Hz. (The source game ran at 60.1.) While the display is on, vertical
// blank sets the timer to end 1.4 ms later instead, so that the music never
// delays work that has to be done during the blank.
#define TIMER_START (uint8_t)(256 - 136)
#define TIMER_AFTER_VBLANK (uint8_t)(256 - 12)

#define REST 0x7F
#define LENGTH 0x80 // up to 0xBF
#define INSTRUMENT 0xC0
#define LOOP 0xC1
#define NEXT 0xC2
#define GOTO 0xC3
#define END 0xC4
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

typedef struct {
    stream_t stream;
    volatile uint8_t *port; // NRx3
    uint8_t volume; // NRx2 as last written
    uint8_t timer;  // triangle: frames until it stops; noise: until the next step
    uint8_t high;   // of the frequency as last written
    uint16_t frequency;
    const uint8_t *envelope; // noise: steps of the drum hit
    const uint8_t *bend;
} channel_t;

static channel_t channels[4];
static volatile uint8_t song; // 0: none
static volatile uint8_t playing; // the interrupt leaves all state alone if 0
static uint8_t bank;

static void silence(void) {
    NR12_REG = SILENT;
    NR14_REG = TRIGGER;
    NR22_REG = SILENT;
    NR24_REG = TRIGGER;
    NR32_REG = 0;
    NR42_REG = SILENT;
    NR44_REG = TRIGGER;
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
        ld   h, b           ; GOTO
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
        if (!volume) return;
        c->envelope++;
    } else {
        note = advance(c);
        c->envelope = c->bend = 0;
        volume = SILENT;
        if (note != REST) {
            start_note(c, note);
            instrument = c->stream.instrument;
            c->port[-2] = instrument->duty;
            volume = instrument->volume;
            c->envelope = instrument->envelope;
        }
    }
    if (volume == c->volume) return;
    c->volume = volume;
    port = c->port;
    port[-1] = volume;
    port[1] = TRIGGER | c->high; // a new volume needs a restart
}

// Channel 3 never stops, so that the wave goes on smoothly between notes.
static void triangle(void) {
    channel_t *c = &channels[2];
    uint8_t note;
    if (--c->stream.left) {
        bend(c);
        if (c->timer && !--c->timer) NR32_REG = 0;
        return;
    }
    note = advance(c);
    c->bend = 0;
    c->timer = 0;
    if (note != REST) {
        start_note(c, note);
        c->timer = c->stream.gate;
    }
    NR32_REG = c->timer ? 0x20 : 0;
}

static void noise(void) {
    channel_t *c = &channels[3];
    const uint8_t *step;
    if (!--c->stream.left) {
        c->envelope = CHUNK->hits[advance(c) & 31];
        c->timer = 1;
    }
    if (!c->timer || --c->timer) return;
    step = c->envelope;
    c->timer = *step++;
    if (!c->timer) return;
    NR43_REG = step[1];
    if (*step) {
        NR42_REG = *step;
        NR44_REG = TRIGGER;
    }
    c->envelope = step + 2;
}

static void tick(void) {
    uint8_t mapped;
    if (!playing) return;
    // SWITCH_ROM stores the number before it writes the bank register, so a
    // switch interrupted halfway still ends with the right bank.
    mapped = _current_bank;
    SWITCH_ROM_MBC5(bank);
    pulse(&channels[0]);
    pulse(&channels[1]);
    triangle();
    noise();
    SWITCH_ROM_MBC5(mapped);
    if (playing) return;
    silence();
    song = 0;
}

static void follow_display(void) {
    TIMA_REG = TIMER_AFTER_VBLANK;
}

void music_play(uint8_t number) {
    asset_t asset;
    channel_t *c;
    const uint8_t *const *stream;
    uint8_t i, mapped;

    if (!number || number == song) return;
    playing = 0;
    silence();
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

void music_init(void) {
    uint8_t i;
    NR52_REG = 0x80;
    NR51_REG = 0xFF;
    NR50_REG = 0x77;
    NR10_REG = 0;
    for (i = 0; i != 8; i++) {
        AUD3WAVE[i] = 0xFE - i * 0x22;
        AUD3WAVE[i + 8] = 0x01 + i * 0x22;
    }
    NR30_REG = 0x80;
    silence();
    NR34_REG = TRIGGER;
    channels[0].port = &NR13_REG;
    channels[1].port = &NR23_REG;
    channels[2].port = &NR33_REG;
    CRITICAL {
        add_TIM(tick);
        add_VBL(follow_display);
    }
    TMA_REG = TIMER_START;
    TIMA_REG = TIMER_START;
    TAC_REG = TACF_START | TACF_4KHZ;
    set_interrupts(VBL_IFLAG | TIM_IFLAG);
}
