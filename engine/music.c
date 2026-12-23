#include "music.h"

#include <gb/cgb.h>
#include <gb/hardware.h>

#include "pack.h"

// The music runs from the timer, which goes on while the display is off: 8192 /
// 136 = 60.2 Hz. (The source game ran at 60.1.) While the display is on, vertical
// blank sets the timer to end 1.4 ms later instead, so that the music never
// delays work that has to be done during the blank.
//
// Channel 3 plays the bass. Now and then it plays a sampled drum instead, with the
// bass mixed in: 32 samples at a time, at 8192 Hz, from an interrupt for each. As
// the timer counts at the same rate, 32 of its steps are exactly one block. The
// music's own work is then done after one of these interrupts.
#define TIMER_START (uint8_t)(256 - 136)
#define TIMER_AFTER_VBLANK (uint8_t)(256 - 12)

#define TIMER_BLOCK (uint8_t)(256 - 32)
#define SAMPLE_RATE 1792 // NRx3 and NRx4 for 8192 Hz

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
    const uint8_t *hits[32]; // sample or 0, then steps for the noise
    uint16_t steps[72]; // for `step` below, by note
    uint8_t blocks[2]; // in each sample
} chunk_t;

// Every chunk fills its bank.
#define CHUNK ((const chunk_t *)0x4000)
// Pages 0x42 and 0x43 hold tables for mix(), then come the samples.
#define SAMPLES ((const uint8_t *)0x4400)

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

static uint8_t bass[2]; // NR33 and NR34 for the bass, also while a drum plays
static uint16_t bass_step;
static volatile uint8_t left; // blocks of the drum still to start, plus 1; 0: no drum
static uint8_t due; // interrupts until the music's turn
static uint8_t beat; // interrupts since then
static uint8_t late; // the next block has yet to be mixed
static uint8_t block[16]; // for wave RAM
static uint8_t half;
static const uint8_t *sample;
// In the bass's cycle of 65536: position, and advance per sample.
static uint16_t phase, step;
#define LOWEST 0x7800 // where the wave is 0, as it is when silent
#define MIDDLE 0xC000

// Copies block[] to wave RAM. The channel must be off for that, but not for long.
static void load_block(void) __naked {
    __asm
        xor  a, a
        ldh  (_NR30_REG), a
        ld   hl, #_block
        .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
        ld   a, (hl+)
        ldh  (0xFF30 + n), a
        .endm
        ld   a, #0x80
        ldh  (_NR30_REG), a
        ret
    __endasm;
}

// Adds the bass to the next 32 samples, which lie within a page. Per sample, in C:
//
//     phase += step;
//     out = clip[(uint8_t)(*sample++ + triangle[phase >> 8])];
static void mix_block(void) __naked {
    __asm
        ld   hl, #_sample
        ld   a, (hl+)
        ld   d, (hl)
        ld   e, a
        ld   hl, #_step
        ld   a, (hl+)
        ld   b, (hl)
        ld   c, a
        ld   hl, #_phase
        ld   a, (hl+)
        ld   h, (hl)
        ld   l, a
    1$:
        add  hl, bc
        push hl
        ld   l, h
        ld   h, #0x42
        ld   a, (de)
        inc  de
        add  a, (hl)
        inc  h
        ld   l, a
        ld   a, (hl)
        swap a
        ld   (_half), a
        pop  hl
        add  hl, bc
        push hl
        ld   l, h
        ld   h, #0x42
        ld   a, (de)
        inc  de
        add  a, (hl)
        inc  h
        ld   l, a
        ld   a, (_half)
        or   a, (hl)
        pop  hl
        push af             ; collect the bytes on the stack
        ld   a, e
        and  a, #31
        jr   nz, 1$
        ld   a, l
        ld   (_phase), a
        ld   a, h
        ld   (_phase + 1), a
        ld   hl, #_sample
        ld   a, e
        ld   (hl+), a
        ld   (hl), d
        ld   hl, #_block + 15
        ld   b, #16
    2$:
        pop  de
        ld   a, d
        ld   (hl-), a
        dec  b
        jr   nz, 2$
        ret
    __endasm;
}

// Prepares the next block: after the drum's last one, the bass alone, starting
// where the mixed one will be in its cycle.
static void mix(void) {
    uint8_t mapped = _current_bank;
    uint8_t i, from;
    if (left == 1) {
        from = (uint8_t)(phase >> 8) >> 4;
        for (i = 0; i != 16; i++) {
            block[i] = from < 8 ? 0xFE - from * 0x22 : (from - 8) * 0x22 + 1;
            from = (from + 1) & 15;
        }
        return;
    }
    step = bass_step;
    if (!channels[2].timer) // no bass: go to the middle, and back at the end
        step = (int16_t)((left > 5 ? MIDDLE : LOWEST) - phase) >> 6;
    SWITCH_ROM_MBC5(bank);
    mix_block();
    SWITCH_ROM_MBC5(mapped);
}

static void set_bass(void) {
    NR32_REG = channels[2].timer ? 0x20 : 0;
    NR33_REG = bass[0];
    NR34_REG = bass[1];
}

// Gives channel 3 back to the bass.
static void end_drum(void) {
    left = late = 0;
    load_block();
    set_bass();
    NR34_REG = TRIGGER | bass[1];
    TMA_REG = TIMER_START;
    TIMA_REG = due ? TIMER_AFTER_VBLANK : TIMER_START;
    due = 0;
}

static void start_drum(uint8_t number) {
    CRITICAL {
        sample = SAMPLES;
        if (--number) sample += (uint16_t)CHUNK->blocks[0] << 5;
        if (!left) {
            phase = LOWEST;
            due = beat = 0;
        }
        left = CHUNK->blocks[number] + 1;
        late = 0;
        mix();
        TMA_REG = TIMER_BLOCK;
        TIMA_REG = 0xFF; // at once
    }
}

static void next_block(void) {
    if (!--left) {
        end_drum();
        return;
    }
    load_block();
    NR32_REG = 0x20;
    NR33_REG = (uint8_t)SAMPLE_RATE;
    NR34_REG = TRIGGER | SAMPLE_RATE >> 8;
    // Mixing takes 7 lines. Do it 12 steps later if it would get in the way of
    // the vertical blank.
    if ((uint8_t)(LY_REG - 136) < 12) {
        late = 1;
        TIMA_REG = TIMER_AFTER_VBLANK;
    } else {
        mix();
    }
}

static void stop_drum(void) {
    left = 1;
    mix();
    end_drum();
}

static void silence(void) {
    NR12_REG = SILENT;
    NR14_REG = TRIGGER;
    NR22_REG = SILENT;
    NR24_REG = TRIGGER;
    channels[2].timer = 0;
    CRITICAL {
        if (left) stop_drum();
        NR32_REG = 0;
    }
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
    volatile uint8_t *port = c->port; // for channel 3: bass[]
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
        if (c->timer) c->timer--;
    } else {
        note = advance(c);
        c->bend = 0;
        c->timer = 0;
        if (note != REST) {
            start_note(c, note);
            c->timer = c->stream.gate;
            bass_step = CHUNK->steps[note];
        }
    }
    if (!left) set_bass();
}

static void noise(void) {
    channel_t *c = &channels[3];
    const uint8_t *step;
    if (!--c->stream.left) {
        step = CHUNK->hits[advance(c) & 31];
        c->timer = 1;
        c->envelope = step + 1;
        if (*step) start_drum(*step);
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

static void timer(void) {
    if (!left) {
        tick();
        return;
    }
    if (late) {
        late = 0;
        TIMA_REG += 12; // the rest of the block
        mix();
    } else {
        next_block();
        beat++;
    }
    if (LCDC_REG & LCDCF_ON) {
        if (!due || --due) return;
    } else {
        if (!left || beat < 4) return;
    }
    beat = 0;
    enable_interrupts(); // the next block will not wait
    tick();
}

static void follow_display(void) {
    if (!left) TIMA_REG = TIMER_AFTER_VBLANK;
    else due = TIMA_REG > TIMER_AFTER_VBLANK || IF_REG & TIM_IFLAG ? 2 : 1;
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
    NR52_REG = 0x80;
    NR51_REG = 0xFF;
    NR50_REG = 0x77;
    NR10_REG = 0;
    silence();
    stop_drum(); // starts channel 3
    channels[0].port = &NR13_REG;
    channels[1].port = &NR23_REG;
    channels[2].port = bass;
    CRITICAL {
        add_TIM(timer);
        add_VBL(follow_display);
    }
    TAC_REG = TACF_START | TACF_4KHZ;
    set_interrupts(VBL_IFLAG | TIM_IFLAG);
}
