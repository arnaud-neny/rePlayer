// PreTracker 2 support (PRT version 0x20) - rePlayer
//
// Reverse engineered from PreTracker2.exe, cross-checked with the Amiga replayer (Prt2Player.bin).
// PreTracker 2 shares its pattern/instrument model with the first version, but:
// - waves are a patch of up to 16 nodes (oscillators, filter, adsr, delay...) compiled to a small synth program
// - pattern cells and instrument steps are 4 bytes, instrument infos are 20 bytes, wave infos are 0x412 bytes
// - there are 64 instruments (0x01-0x1F: instruments, 0x21-0x3F: sound effects)
// - instruments got echo voices, automatic arpeggio and an extended adsr
// - patterns got the 6xx (wave offset), 7xx (wave step) and 8xy (volume + last pitch slide) commands
// The integer truncations are intentional: they are what the original does.

#include "pretracker_internal.h"

#include <math.h>
#include <string.h>

#define V2_MAX_INSTRUMENTS 64
#define V2_INST_INFO_SIZE 20
#define V2_WAVE_INFO_SIZE 0x412
#define V2_CELL_SIZE 4
#define V2_NUM_NODES 17
#define V2_NODE_SIZE 0x28
#define V2_NODE_NONE 0xFF
#define V2_EXTRA_OCTAVES 2
#define V2_NUM_VOICES 32
#define V2_VOICE_RECORDS 128
#define V2_PERIOD_TABLE_SIZE (36 * 16 + 1)
#define V2_NO_LOOP 0xFFFF
#define V2_NO_WAVE 0xFF

// Wave node types, they are also the synth program opcodes
enum {
    V2_OP_NONE       = 0x00,
    V2_OP_SAW        = 0x01,
    V2_OP_TRIANGLE   = 0x02,
    V2_OP_PULSE      = 0x03,
    V2_OP_SINE       = 0x04,
    V2_OP_NOISE      = 0x05,
    V2_OP_MULTIPLY   = 0x06,
    V2_OP_ADD        = 0x07,
    V2_OP_AVERAGE    = 0x08,
    V2_OP_SINE_SHAPE = 0x09,
    V2_OP_FILTER     = 0x0A,
    V2_OP_CHORD      = 0x0B,
    V2_OP_CROSSFADE  = 0x0C,
    V2_OP_SAMPLE     = 0x0D,
    V2_OP_ATTACK     = 0x0E, // adsr node, the program switches to the next opcodes while running
    V2_OP_DECAY      = 0x0F,
    V2_OP_SUSTAIN    = 0x10,
    V2_OP_RELEASE    = 0x11,
    V2_OP_DELAY      = 0x12,
    V2_OP_REVERB     = 0x13, // ported from the Amiga replayer: the synth of PreTracker2.exe ignores it (no output at all)
    V2_OP_LERP       = 0x14,
    V2_OP_XOR        = 0x15,
    V2_OP_SHIFT      = 0x16,
    V2_OP_OUT        = 0xFF,
};

typedef enum {
    V2_LOOP_NONE    = 0,
    V2_LOOP_SIMPLE  = 1,
    V2_LOOP_SUBLOOP = 2,
} V2LoopMode;

typedef struct {
    u32 type;
    u8 inputs[3]; // node index or V2_NODE_NONE to use the matching parameter
    bool bypass;
    i16 params[8];
} V2Node;

typedef struct {
    u16 loop_start;
    u16 loop_end;
    u16 subloop_len;
    u8 allow_9xx;
    u8 subloop_wait;
    u16 subloop_step;
    u16 used_len;
    u16 start_offset;
    u8 loop_mode;
    u32 full_len;
    V2Node nodes[V2_NUM_NODES];
} V2Wave;

typedef struct {
    u8 opcode;
    u8 inputs[3];
    u8 num_words;
    u16 words[7];
} V2Op;

typedef struct {
    u32 num_ops;
    u32 byte_size; // size of the program in the exported format
    V2Op ops[V2_NUM_NODES];
} V2Program;

typedef struct {
    u8 vibrato_delay;
    u8 vibrato_depth;
    u8 vibrato_speed;
    u8 adsr_attack;
    u8 adsr_decay;
    u8 adsr_sustain;
    u8 adsr_release;
    u8 num_steps;
    u8 echo_interval;
    u8 echo_decay;
    u8 volume;
    u8 default_wave; // 1-based
    u8 arp_speed;
    u8 echo_volume;
    u8 echo_flags;
    u8 unused[5];
} V2InstrumentInfo;

typedef struct {
    i16 pos;
    i16 depth;
    i16 speed;
    u16 delay;
} V2Vibrato;

typedef struct {
    u16 period;
    u16 length;
    u16 loop_offset;
    u32 ptr;
    u8 volume;
} V2EchoRecord;

typedef struct {
    u8 interval;
    u8 counter;
    f32 level;
    f32 decay;
    bool active;
    bool recording;
    u8 silent_ticks;
    u8 on_ticks; // interval is counted in ticks (1) or in rows (0)
    u16 num_records;
    u16 read_pos;
    V2EchoRecord records[V2_VOICE_RECORDS];
} V2EchoVoice;

typedef struct {
    u8 arp_notes[3];
    u16 last_trigger_len;
    u16 pat_vol;
    i16 pat_vol_slide;
    u8 porta_speed;
    i8 release_delay;
    u8 second_inst;
    u8 second_inst_delay;
    u8 new_inst;
    u8 wave_offset;
    u8 note_off_delay;
    i8 note_delay;
    u16 porta_dest;
    i16 pat_pitch_slide;
    i16 last_pitch_slide;
    u16 wave_add;
    u16 wave_step;
    u16 wave_step_count;
    u8 track_delay; // 0xFF = stop
    u8 track_delay_pos;
    u8 track_delay_vol;
    i16 inst_vol;
    u8 inst;
    u16 wave;
    u16 arp_speed;
    u16 arp_timer;
    u16 loaded_vol;
    u16 arp_note;
    i16 subloop_dir;
    bool pitch_pinned;
    bool vibrato_override;
    i16 inst_vol_slide;
    i16 inst_pitch;
    u16 port_pitch;
    u16 note_pitch;
    i16 inst_pitch_slide;
    u16 subloop_wait;
    i32 loop_offset;
    u16 inst_vol_scale;
    const V2InstrumentInfo* info;
    const V2Wave* wave_info;
    u32 adsr_phase;
    u8 adsr_attack;
    u8 adsr_decay;
    u8 adsr_sustain;
    u8 adsr_release;
    f32 adsr_level;
    V2Vibrato vibrato;
    i8 step;
    u8 step_speed;
    u8 step_ticks;
    OutputChannelData out;
    OutputChannelData track_delay_buffer[MAX_TRACK_DELAY];
    u8 num_voices;
    i8 current_voice;
    u8 arp_index;
    V2EchoVoice voices[V2_NUM_VOICES];
} V2Channel;

struct PreTrackerV2 {
    // Song data
    const u8* data;
    u32 size;
    u32 pattern_end;
    u8 num_subsongs;
    u8 num_steps;
    u8 max_pattern;
    u16 num_positions;
    u16 restart_position;
    const u8* positions;
    const u8* patterns;
    V2InstrumentInfo instruments[V2_MAX_INSTRUMENTS];
    const u8* instrument_steps[V2_MAX_INSTRUMENTS];
    V2Wave waves[MAX_WAVES];
    u32 wave_offsets[MAX_WAVES]; // offset in the sample buffer

    // Sequencer state
    u16 position;
    u8 row;
    i8 pattern_break;
    i8 position_jump;
    u8 speed;
    u8 ticks;
    bool playing;
    V2Channel channels[NUM_CHANNELS];

    u16 period_table[V2_PERIOD_TABLE_SIZE];
};

static const u8 s_v2_num_words[] = { 0, 2, 2, 3, 2, 2, 2, 2, 2, 2, 4, 7, 3, 6, 6, 0, 0, 0, 3, 2, 3, 2, 2 };

static const f32 s_v2_ratios[NOTES_IN_OCTAVE + 1] = {
    1.0f, 1.05946f, 1.12246f, 1.18920f, 1.25992f, 1.33483f, 1.41421f,
    1.49830f, 1.58740f, 1.68179f, 1.78179f, 1.88774f, 2.0f
};

static const u16 s_v2_periods[37] = {
    848, 800, 754, 712, 672, 633, 598, 566, 534, 504, 476, 448,
    424, 400, 377, 356, 337, 318, 300, 283, 267, 252, 238, 224,
    212, 200, 189, 178, 168, 159, 150, 141, 134, 126, 120, 113, 113
};

static const u8 s_v2_vib_delays[16] = { 0, 4, 8, 10, 12, 14, 16, 18, 20, 24, 32, 40, 56, 96, 150, 255 };
static const u8 s_v2_vib_speeds[16] = { 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 20, 40, 80 };
static const u8 s_v2_vib_depths[16] = { 0, 8, 9, 10, 11, 12, 13, 14, 18, 20, 28, 40, 50, 70, 160, 255 };

static i32 clamp16(i32 value) {
    return value > 0x7FFF ? 0x7FFF : value < -0x8000 ? -0x8000 : value;
}

static u16 abs16(u16 value) {
    return (i16)value < 0 ? (u16)-(i32)value : value;
}

// ---------------------------------------------------------------------------------------------------------------------
// Parser

static bool v2_fits(const PreTrackerV2* v2, u32 offset, u32 length) {
    return offset <= v2->size && length <= v2->size - offset;
}

static bool v2_read_names(const PreTrackerV2* v2, u32 offset, u32 count, u32* names_end) {
    if (offset >= v2->size)
        return false;
    const u8* cursor = v2->data + offset;
    for (u32 i = 0; i < count; i++) {
        if (!pretracker_read_name_record(&cursor, v2->data + v2->size, NULL, 0))
            return false;
    }
    *names_end = (u32)(cursor - v2->data);
    return true;
}

static bool v2_select_subsong(PreTrackerV2* v2, SongState* song, int subsong) {
    u32 posd_offset = read_be32(v2->data + 0x04);
    u32 patt_offset = read_be32(v2->data + 0x08);
    if (subsong < 0 || subsong >= v2->num_subsongs)
        subsong = 0;

    const u8* header = v2->data + posd_offset;
    u32 positions_offset = posd_offset + (u32)v2->num_subsongs * 8;
    for (int i = 0; i < subsong; i++, header += 8)
        positions_offset += (u32)header[3] * NUM_CHANNELS * 2;

    u8 num_positions = header[3];
    u8 num_steps = header[2];
    u32 patterns_offset = read_be32(header + 4);
    if (num_positions == 0 || num_steps == 0 || patterns_offset > v2->size - patt_offset ||
        !v2_fits(v2, positions_offset, (u32)num_positions * NUM_CHANNELS * 2))
        return false;
    patterns_offset += patt_offset;

    // only the patterns used by the positions have to be in the file
    const u8* positions = v2->data + positions_offset;
    u8 max_pattern = 0;
    for (u32 i = 0; i < (u32)num_positions * NUM_CHANNELS; i++) {
        if (positions[i * 2] > max_pattern)
            max_pattern = positions[i * 2];
    }
    u32 pattern_size = (u32)num_steps * V2_CELL_SIZE;
    if (patterns_offset > v2->pattern_end || max_pattern * pattern_size > v2->pattern_end - patterns_offset)
        return false;

    v2->restart_position = header[0] < num_positions ? header[0] : 0;
    v2->num_steps = num_steps;
    v2->num_positions = num_positions;
    v2->max_pattern = max_pattern;
    v2->positions = positions;
    v2->patterns = v2->data + patterns_offset;

    // shared with the song queries
    song->num_subsongs = v2->num_subsongs;
    song->num_steps = num_steps;
    song->num_patterns = max_pattern;
    song->pat_pos_len = num_positions;
    song->pat_restart_pos = v2->restart_position;
    song->pos_data_adr = (u8*)positions;
    song->patterns_ptr = (u8*)v2->patterns;
    return true;
}

static void v2_parse_wave(V2Wave* wave, const u8* data) {
    wave->loop_start = read_be16(data);
    wave->loop_end = read_be16(data + 0x02);
    wave->subloop_len = read_be16(data + 0x04);
    wave->allow_9xx = data[0x06];
    wave->subloop_wait = data[0x07];
    wave->subloop_step = read_be16(data + 0x08);
    wave->used_len = read_be16(data + 0x0A);
    wave->start_offset = read_be16(data + 0x0C);
    wave->loop_mode = data[0x0E];
    wave->full_len = (data[0x10] + 1u) * 128;

    // the nodes are the only little endian part of the file
    const u8* node_data = data + 0x11;
    for (u32 i = 0; i < V2_NUM_NODES; i++, node_data += V2_NODE_SIZE) {
        V2Node* node = &wave->nodes[i];
        node->type = node_data[0] | (node_data[1] << 8) | (node_data[2] << 16) | ((u32)node_data[3] << 24);
        if (node->type > V2_OP_SHIFT && node->type != V2_OP_OUT)
            node->type = V2_OP_NONE;
        for (u32 j = 0; j < 3; j++)
            node->inputs[j] = node_data[4 + j] < V2_NUM_NODES ? node_data[4 + j] : V2_NODE_NONE;
        for (u32 j = 0; j < 8; j++)
            node->params[j] = (i16)(node_data[8 + j * 2] | (node_data[9 + j * 2] << 8));
        node->bypass = (node_data[0x26] & 1) != 0;
    }
}

static u32 v2_parse(PreTrackerV2* v2, SongState* song, const u8* data, u32 size) {
    v2->data = data;
    v2->size = size;
    if (size < 0x40)
        return 0;

    u32 posd_offset = read_be32(data + 0x04);
    u32 patt_offset = read_be32(data + 0x08);
    u32 inst_offset = read_be32(data + 0x0C);
    u32 wave_offset = read_be32(data + 0x10);
    u32 num_instruments = data[0x3C];
    u32 num_waves = data[0x3D];
    v2->num_subsongs = data[0x3E];
    if (num_instruments > V2_MAX_INSTRUMENTS || num_waves > MAX_WAVES || v2->num_subsongs == 0 ||
        patt_offset > size || !v2_fits(v2, posd_offset, (u32)v2->num_subsongs * 8))
        return 0;
    v2->pattern_end = inst_offset > patt_offset && inst_offset < size ? inst_offset : size;

    // Instruments
    u32 offset;
    if (!v2_read_names(v2, inst_offset, V2_MAX_INSTRUMENTS, &offset) ||
        !v2_fits(v2, offset, num_instruments * V2_INST_INFO_SIZE))
        return 0;
    u32 steps_offset = offset + num_instruments * V2_INST_INFO_SIZE;
    for (u32 i = 0; i < num_instruments; i++, offset += V2_INST_INFO_SIZE) {
        V2InstrumentInfo* info = &v2->instruments[i];
        memcpy(info, data + offset, V2_INST_INFO_SIZE);
        info->vibrato_delay &= 15;
        info->vibrato_depth &= 15;
        info->vibrato_speed &= 15;
        if (!v2_fits(v2, steps_offset, (u32)info->num_steps * V2_CELL_SIZE))
            return 0;
        v2->instrument_steps[i] = data + steps_offset;
        steps_offset += (u32)info->num_steps * V2_CELL_SIZE;
    }

    // Waves
    if (!v2_read_names(v2, wave_offset, MAX_WAVES, &offset))
        return 0;
    offset += offset & 1;
    if (!v2_fits(v2, offset, num_waves * V2_WAVE_INFO_SIZE))
        return 0;
    for (u32 i = 0; i < num_waves; i++, offset += V2_WAVE_INFO_SIZE)
        v2_parse_wave(&v2->waves[i], data + offset);

    // Every subsong has to be valid
    for (int i = v2->num_subsongs - 1; i >= 0; i--) {
        if (!v2_select_subsong(v2, song, i))
            return 0;
    }

    // The sample buffer starts with 2 bytes of silence
    u32 total_len = 2;
    song->num_waves = MAX_WAVES;
    for (u32 i = 0; i < MAX_WAVES; i++) {
        u32 full_len = v2->waves[i].full_len;
        u32 wave_len = full_len;
        for (u32 octave = 1; octave <= V2_EXTRA_OCTAVES; octave++)
            wave_len += full_len >> octave;
        v2->wave_offsets[i] = total_len;
        song->wavelength_table[i] = full_len;
        song->wavetotal_table[i] = wave_len;
        total_len += wave_len;
    }
    return total_len;
}

// ---------------------------------------------------------------------------------------------------------------------
// Wave compiler: turn the node patch into a linear synth program

static bool v2_is_node_used(const V2Node* nodes, u32 from, u32 target, u32* visited) {
    if (*visited & (1u << from))
        return false;
    *visited |= 1u << from;
    for (u32 i = 0; i < 3; i++) {
        u32 input = nodes[from].inputs[i];
        if (input == target)
            return true;
        if (input != V2_NODE_NONE && v2_is_node_used(nodes, input, target, visited))
            return true;
    }
    return false;
}

// Remove the dangling links and the nodes without any effect on the output
static bool v2_prune_nodes(V2Node* nodes) {
    u32 out_index = 0;
    while (out_index < V2_NUM_NODES && nodes[out_index].type != V2_OP_OUT)
        out_index++;
    if (out_index == V2_NUM_NODES)
        return false;

    for (u32 i = 0; i < V2_NUM_NODES; i++) {
        for (u32 j = 0; j < 3; j++) {
            u8* input = &nodes[i].inputs[j];
            if (*input != V2_NODE_NONE && (*input == i || nodes[*input].type == V2_OP_NONE))
                *input = V2_NODE_NONE;
        }
    }
    for (u32 i = 0; i < V2_NUM_NODES; i++) {
        u32 visited = 0;
        if (i != out_index && nodes[i].type != V2_OP_NONE && !v2_is_node_used(nodes, out_index, i, &visited))
            nodes[i].type = V2_OP_NONE;
    }
    return true;
}

// Order the nodes to have the inputs of a node processed before the node itself
static bool v2_sort_nodes(V2Node* nodes) {
    struct {
        u8 node;
        u8 inputs[3];
    } pending[V2_NUM_NODES];
    u32 num_pending = 0;
    for (u32 i = 0; i < V2_NUM_NODES; i++) {
        if (nodes[i].type != V2_OP_NONE) {
            pending[num_pending].node = (u8)i;
            memcpy(pending[num_pending].inputs, nodes[i].inputs, 3);
            num_pending++;
        }
    }

    u8 order[V2_NUM_NODES];
    u8 remap[V2_NUM_NODES] = { 0 };
    u32 num_nodes = 0;
    while (num_pending > 0) {
        u32 previous_num_pending = num_pending;
        for (u32 i = 0; i < num_pending;) {
            const u8* inputs = pending[i].inputs;
            if (inputs[0] != V2_NODE_NONE || inputs[1] != V2_NODE_NONE || inputs[2] != V2_NODE_NONE) {
                i++;
                continue;
            }
            u8 node = pending[i].node;
            for (u32 j = 0; j < num_pending; j++) {
                for (u32 k = 0; k < 3; k++) {
                    if (pending[j].inputs[k] == node)
                        pending[j].inputs[k] = V2_NODE_NONE;
                }
            }
            remap[node] = (u8)num_nodes;
            order[num_nodes++] = node;
            num_pending--;
            memmove(&pending[i], &pending[i + 1], (num_pending - i) * sizeof(pending[0]));
        }
        if (num_pending == previous_num_pending) // nodes in a loop, the tracker doesn't allow this
            return false;
    }

    V2Node sorted[V2_NUM_NODES];
    memset(sorted, 0, sizeof(sorted));
    for (u32 i = 0; i < num_nodes; i++) {
        sorted[i] = nodes[order[i]];
        for (u32 j = 0; j < 3; j++) {
            if (sorted[i].inputs[j] != V2_NODE_NONE)
                sorted[i].inputs[j] = remap[sorted[i].inputs[j]];
        }
    }
    memcpy(nodes, sorted, sizeof(sorted));
    return true;
}

// 16.16 multiplier for an exponential envelope
static u16 v2_envelope_rate(i16 param) {
    if (param == 0)
        return 0;
    f32 x = (f32)pow((256.0f - (f32)param) * (1.0f / 256.0f), 3.0);
    f32 value = ((1.0f - x) * 128.0f + 128.0f) * x;
    f32 scale = fmaf(value * (1.0f / 256.0f), 31.0f, 1.0f);
    return (u16)(i32)(65535.0f - scale * value);
}

static u16 v2_looped_len(const V2Wave* wave) {
    return wave->loop_mode == V2_LOOP_SIMPLE ? (u16)(wave->loop_end - wave->loop_start) : wave->used_len;
}

// Sample speed as a 8.8 fixed point value
static u16 v2_sample_rate(i32 semitone, i16 fine_tune) {
    i32 octave = semitone >> 31;
    while (abs(semitone) >= NOTES_IN_OCTAVE) {
        octave += semitone < 0 ? -1 : 1;
        semitone += semitone < 0 ? NOTES_IN_OCTAVE : -NOTES_IN_OCTAVE;
    }
    if (octave < 0)
        semitone = NOTES_IN_OCTAVE - abs(semitone);
    f32 ratio = (f32)((f64)fine_tune / 384.0) + s_v2_ratios[semitone];
    for (; octave < 0; octave++)
        ratio *= 0.5f;
    for (; octave > 0; octave--)
        ratio += ratio;
    return (u16)(i32)(ratio * 256.0f);
}

static u16 v2_chord_rate(i32 semitone) {
    f32 ratio = 1.0f;
    for (; semitone >= NOTES_IN_OCTAVE; semitone -= NOTES_IN_OCTAVE)
        ratio *= 2.0f;
    for (; semitone < 0; semitone += NOTES_IN_OCTAVE)
        ratio *= 0.5f;
    return (u16)(i32)floorf(ratio * s_v2_ratios[semitone] * 256.0f);
}

static void v2_compile_adsr(const V2Node* node, u16* words) {
    words[0] = (u16)(0x7FFF / (node->params[0] * 16 + 1));
    words[1] = v2_envelope_rate(node->params[1]);
    words[2] = (u16)(node->params[2] * 128 > 0x7FFF ? 0x7FFF : node->params[2] * 128);
    words[3] = (u16)(node->params[3] * node->params[3] / 2);
    words[4] = v2_envelope_rate(node->params[4]);
    if (words[4] == 0)
        words[4] = 1;
    words[5] = (u16)(node->params[5] * 256 > 0xFFFF ? 0xFFFF : node->params[5] * 256);
    words[2] = (u16)(i32)((f32)words[5] / 65535.0f * (f32)words[2]);
}

static void v2_compile_wave(const PreTrackerV2* v2, u32 wave_index, V2Program* program) {
    memset(program, 0, sizeof(*program));

    V2Node nodes[V2_NUM_NODES];
    memcpy(nodes, v2->waves[wave_index].nodes, sizeof(nodes));
    if (!v2_prune_nodes(nodes) || !v2_sort_nodes(nodes))
        return;

    program->byte_size = 2;
    for (u32 i = 0; i < V2_NUM_NODES && nodes[i].type != V2_OP_OUT; i++) {
        V2Node* node = &nodes[i];
        if (node->type == V2_OP_NONE)
            continue;
        if (node->bypass) {
            // add 0 to the first input
            node->type = V2_OP_ADD;
            node->params[0] = node->params[1] = 0;
            node->inputs[1] = V2_NODE_NONE;
        }

        V2Op* op = &program->ops[program->num_ops];
        op->opcode = (u8)node->type;
        memcpy(op->inputs, node->inputs, 3);
        op->num_words = 0;

        if (op->opcode == V2_OP_ATTACK) {
            v2_compile_adsr(node, op->words);
            op->num_words = 6;
        } else if (op->opcode == V2_OP_SAMPLE || op->opcode == V2_OP_CHORD) {
            // these only have access to the previous waves
            i32 source_index = node->params[0] - 1;
            bool is_valid = source_index >= 0 && source_index < (i32)wave_index;
            const V2Wave* source = &v2->waves[is_valid ? source_index : 0];
            op->words[0] = (u16)source_index;
            if (op->opcode == V2_OP_SAMPLE) {
                op->words[1] = (u16)source->full_len;
                op->words[2] = v2_looped_len(source);
                op->words[3] = v2_sample_rate(node->params[1], node->params[2]);
                op->words[4] = (u16)node->params[3];
                i32 end = node->params[3] + node->params[4];
                op->words[5] = is_valid ? (u16)(end > 0x7FFF ? 0x7FFF : end) : 0;
                op->num_words = 6;
            } else {
                if (!is_valid) { // does nothing, not even an output
                    program->byte_size += 4;
                    continue;
                }
                for (u32 j = 0; j < 4; j++) {
                    i32 semitone = node->params[1 + j];
                    op->words[1 + j] = 0x100;
                    if (j == 0)
                        op->words[1] = v2_chord_rate(semitone);
                    else if (semitone != 0)
                        op->words[1 + j] = v2_chord_rate(semitone + node->params[1]);
                }
                op->words[5] = (u16)source->full_len;
                op->words[6] = v2_looped_len(source);
                op->num_words = 7;
            }
        } else {
            for (u32 j = 0; j < s_v2_num_words[op->opcode]; j++) {
                if (j >= 3 || node->inputs[j] == V2_NODE_NONE)
                    op->words[op->num_words++] = (u16)node->params[j];
            }
        }
        program->byte_size += 4 + op->num_words * 2;
        program->num_ops++;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Wave synth: 16-bit nodes, 8-bit output

typedef struct {
    u16 outputs[V2_NUM_NODES + 1]; // the first one is never written; not cleared between the waves
    u32 noise[3];
} V2Synth;

typedef struct {
    u16 state[3];
    u16 hold;
    u32 phases[4];
} V2OpState;

// 8 feedback delay lines, shared by all the reverb nodes of a wave
#define V2_REVERB_TAPS 8
#define V2_REVERB_MAX_LEN 797

static const u16 s_v2_reverb_lens[V2_REVERB_TAPS] = { 599, 617, 647, 683, 719, 751, 773, V2_REVERB_MAX_LEN };

typedef struct {
    u16 positions[V2_REVERB_TAPS];
    i8 lines[V2_REVERB_TAPS][V2_REVERB_MAX_LEN];
} V2Reverb;

static u16 v2_reverb_run(V2Reverb* reverb, i16 input, i16 feedback) {
    i32 sum = 0;
    for (u32 i = 0; i < V2_REVERB_TAPS; i++) {
        i8* sample = &reverb->lines[i][reverb->positions[i]];
        i32 value = ((feedback * *sample) >> 16) * 2 + (input >> 8);
        value = value > 127 ? 127 : value < -128 ? -128 : value;
        *sample = (i8)value;
        sum += value;
        if (++reverb->positions[i] == s_v2_reverb_lens[i])
            reverb->positions[i] = 0;
    }
    return (u16)(sum * 32);
}

static u16 v2_sine_shape(u16 value) {
    i32 slope = (i16)(0x7FFF - abs16(value));
    return (u16)(((slope * (i16)value) >> 16) << 3);
}

static void v2_synth_run(V2Synth* synth, V2Program* program, const i8* const* samples, const u32* sample_sizes,
                         i8* output, u32 length) {
    V2OpState states[V2_NUM_NODES];
    V2Reverb reverb;
    const u16* inputs[V2_NUM_NODES][3];
    static const u16 zero = 0;

    synth->noise[0] = 0x793A5678;
    synth->noise[1] = 0x1F3BA921;
    synth->noise[2] = 0;
    memset(states, 0, sizeof(states));
    memset(&reverb, 0, sizeof(reverb));
    for (u32 i = 0; i < program->num_ops; i++) {
        V2Op* op = &program->ops[i];
        u32 word_index = 0;
        for (u32 j = 0; j < 3; j++) {
            if (j >= s_v2_num_words[op->opcode])
                inputs[i][j] = &zero;
            else if (op->inputs[j] == V2_NODE_NONE)
                inputs[i][j] = &op->words[word_index++];
            else
                inputs[i][j] = &synth->outputs[1 + op->inputs[j]];
        }
        if (op->opcode >= V2_OP_SAW && op->opcode <= V2_OP_SINE)
            states[i].state[0] = *inputs[i][1]; // initial phase
    }

    for (u32 pos = 0; pos < length; pos++) {
        u16* out = synth->outputs + 1;
        for (u32 i = 0; i < program->num_ops; i++) {
            V2Op* op = &program->ops[i];
            V2OpState* state = &states[i];
            const u16* words = op->words;
            u16 in0 = *inputs[i][0];
            u16 in1 = *inputs[i][1];
            u16 in2 = *inputs[i][2];

            switch (op->opcode) {
                case V2_OP_SAW:
                    *out++ = state->state[0];
                    state->state[0] += in0;
                    break;

                case V2_OP_TRIANGLE: {
                    u16 phase = state->state[0];
                    state->state[0] += in0;
                    *out++ = (u16)((((i16)phase >= 0 ? phase : (u16)~phase) - 0x4000) * 2);
                    break;
                }

                case V2_OP_PULSE: {
                    i16 phase = (i16)state->state[0];
                    state->state[0] += in0;
                    *out++ = phase >= (i16)abs16(in2) ? 0x7FFF : 0x8000;
                    break;
                }

                case V2_OP_SINE:
                    state->state[0] += in0;
                    *out++ = v2_sine_shape((u16)(state->state[0] - 0x4000));
                    break;

                case V2_OP_NOISE: {
                    i32 phase = (i16)in0 + (i16)state->state[0];
                    if (phase >= 0x8000) {
                        phase -= 0x8000;
                        synth->noise[0] ^= synth->noise[1];
                        synth->noise[2] += synth->noise[1];
                        synth->noise[1] += synth->noise[0];
                        state->hold = (u16)synth->noise[2];
                    }
                    state->state[0] = (u16)phase;
                    *out++ = state->hold;
                    break;
                }

                case V2_OP_MULTIPLY:
                    *out++ = (u16)clamp16(((i16)in0 * (i16)in1) >> 15);
                    break;

                case V2_OP_ADD:
                    *out++ = (u16)clamp16((i16)in0 + (i16)in1);
                    break;

                case V2_OP_AVERAGE:
                    *out++ = (u16)(((i16)in0 + (i16)in1) >> 1);
                    break;

                case V2_OP_SINE_SHAPE:
                    *out++ = v2_sine_shape((u16)(((i16)in0 >> 6) * (i16)in1));
                    break;

                case V2_OP_FILTER: {
                    i32 cutoff = (i16)abs16(in1);
                    i32 band = (i16)state->state[2];
                    i32 low = clamp16((i16)(((band * cutoff) >> 16) * 2) + (i16)state->state[0]);
                    i32 damping = (i16)(0x7FFF - abs16(in2));
                    i32 high = clamp16(((i16)in0 >> 1) - (i16)(((damping * band) >> 16) * 2) - low);
                    band = clamp16((i16)(((high * cutoff) >> 16) * 2) + band);
                    state->state[0] = (u16)low;
                    state->state[1] = (u16)high;
                    state->state[2] = (u16)band;
                    switch (words[op->num_words - 1]) {
                        case 0: *out++ = (u16)clamp16(low * 2); break;
                        case 1: *out++ = (u16)clamp16(high * 2); break;
                        case 2: *out++ = (u16)clamp16(band * 2); break;
                        case 3: *out++ = (u16)clamp16((band + high) * 2); break;
                    }
                    break;
                }

                case V2_OP_CHORD: {
                    const i8* source = samples[words[0]];
                    u32 end = (u32)((i16)words[5] * 256);
                    u32 loop = (u32)((i16)words[6] * 256);
                    u16 sum = 0;
                    for (u32 j = 0; j < 4; j++) {
                        u32 phase = state->phases[j];
                        if ((phase >> 8) < sample_sizes[words[0]])
                            sum = (u16)(sum + source[phase >> 8]);
                        phase += words[1 + j];
                        if (phase >= end)
                            phase -= loop;
                        state->phases[j] = phase;
                        if (words[2 + j] == 0x100)
                            break;
                    }
                    i32 value = (i16)sum >> 1;
                    *out++ = (u16)((value > 127 ? 127 : value < -128 ? -128 : value) * 256);
                    break;
                }

                case V2_OP_CROSSFADE:
                    // nothing is written before the start, so the output is the one from the previous node
                    if (pos >= words[0]) {
                        i32 mix = state->state[0] >> 8;
                        state->state[0] += words[1];
                        *out++ = (u16)((((i16)in0 * (255 - mix)) >> 8) + output[pos - words[0]] * mix);
                    }
                    break;

                case V2_OP_SAMPLE: {
                    u16 value = 0;
                    if ((i32)pos >= (i16)words[4] && (i32)pos < (i16)words[5]) {
                        u32 phase = state->phases[0];
                        if ((phase >> 8) < sample_sizes[words[0]])
                            value = (u16)(samples[words[0]][phase >> 8] * 256);
                        phase += (u32)(i16)words[3];
                        if (phase >= (u32)((i16)words[1] * 256))
                            phase -= (u32)((i16)words[2] * 256);
                        state->phases[0] = phase;
                    }
                    *out++ = value;
                    break;
                }

                case V2_OP_ATTACK: {
                    i32 level = (i16)words[0] + (i16)state->state[0];
                    if (level >= 0x7FFF) {
                        op->opcode = V2_OP_DECAY;
                        state->state[0] = words[5] >> 1;
                        *out++ = state->state[0];
                    } else {
                        state->state[0] = (u16)level;
                        *out++ = (u16)(((u32)(u16)level * words[5]) >> 16);
                    }
                    break;
                }

                case V2_OP_DECAY:
                    state->state[0] = (u16)(((u32)words[1] * state->state[0]) >> 16);
                    if ((i16)state->state[0] <= (i16)words[2]) {
                        state->state[0] = words[2];
                        op->opcode = V2_OP_SUSTAIN;
                    }
                    *out++ = state->state[0];
                    break;

                case V2_OP_SUSTAIN:
                    if (state->state[1]++ == words[3]) {
                        state->state[0] = words[2];
                        op->opcode = V2_OP_RELEASE;
                    }
                    *out++ = state->state[0];
                    break;

                case V2_OP_RELEASE:
                    state->state[0] = (u16)(((u32)words[4] * state->state[0]) >> 16);
                    *out++ = state->state[0];
                    break;

                case V2_OP_DELAY: {
                    i32 delay = (i16)in1;
                    if (delay > 0 && (i32)pos > delay)
                        *out++ = (u16)clamp16((((i16)in2 * output[(i32)pos - delay]) >> 7) + (i16)in0);
                    else
                        *out++ = in0;
                    break;
                }

                case V2_OP_REVERB: {
                    // the feedback is always the first word following the inputs, so when there is none (both inputs are
                    // connected), this is the header of the next opcode
                    u16 feedback = 0x1800 | V2_EXTRA_OCTAVES;
                    if (op->num_words != 0)
                        feedback = words[0];
                    else if (i + 1 < program->num_ops) {
                        u8 opcode = op[1].opcode;
                        if (opcode >= V2_OP_ATTACK && opcode <= V2_OP_RELEASE)
                            opcode = V2_OP_ATTACK; // the original one, not the current phase
                        feedback = (u16)((opcode << 8) | op[1].inputs[0]);
                    }
                    *out++ = v2_reverb_run(&reverb, (i16)in0, (i16)feedback);
                    break;
                }

                case V2_OP_LERP: {
                    i32 delta = (i16)(((i16)in1 - (i16)in0) >> 1);
                    *out++ = (u16)clamp16((i16)in0 + (i16)((delta * (i16)in2) >> 16) * 4);
                    break;
                }

                case V2_OP_XOR:
                    *out++ = in0 ^ in1;
                    break;

                case V2_OP_SHIFT:
                    *out++ = (u16)clamp16((i32)((u32)(i32)(i16)in0 << (in1 & 31)));
                    break;
            }
        }
        output[pos] = (i8)(out[-1] >> 8);
    }
}

static bool v2_generate_waves(const PreTrackerV2* v2, f32* sample_buffer, u32 sample_buffer_size) {
    i8* buffer = (i8*)calloc(sample_buffer_size, 1);
    if (!buffer)
        return false;

    const i8* samples[MAX_WAVES];
    u32 sample_sizes[MAX_WAVES];
    V2Synth synth;
    memset(&synth, 0, sizeof(synth));
    for (u32 i = 0; i < MAX_WAVES; i++) {
        const u32 length = v2->waves[i].full_len;
        i8* sample = buffer + v2->wave_offsets[i];
        samples[i] = sample;

        V2Program program;
        v2_compile_wave(v2, i, &program);
        if (program.byte_size > 6)
            v2_synth_run(&synth, &program, samples, sample_sizes, sample, length);

        // the high octaves are plain decimations
        i8* octave = sample + length;
        for (u32 j = 1; j <= V2_EXTRA_OCTAVES; j++) {
            for (u32 k = 0; k < length; k += 1u << j)
                *octave++ = sample[k];
        }
        sample_sizes[i] = (u32)(octave - sample);
    }

    for (u32 i = 0; i < sample_buffer_size; i++)
        sample_buffer[i] = buffer[i] / 128.0f;
    free(buffer);
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Echo voices: a voice records the output of the channel, and is played back when the channel is quieter

static void v2_echo_decay(V2EchoVoice* voice) {
    voice->level *= voice->decay;
    if (voice->level < 1.0f / 64.0f)
        voice->active = false;
}

static void v2_echo_stop(V2Channel* channel) {
    V2EchoVoice* voice = &channel->voices[channel->current_voice];
    v2_echo_decay(voice);
    if (voice->active)
        voice->read_pos = 0;
    channel->current_voice = -1;
}

static void v2_echo_stop_recording(V2Channel* channel) {
    for (u32 i = 0; i < channel->num_voices; i++)
        channel->voices[i].recording = false;
}

static void v2_echo_new_note(V2Channel* channel, const V2InstrumentInfo* info) {
    channel->release_delay = 0;
    if (channel->current_voice >= 0) {
        channel->voices[channel->current_voice].read_pos = 0;
        channel->current_voice = -1;
    }
    v2_echo_stop_recording(channel);

    // Look for a free voice, or recycle the quietest one
    u32 index = 0;
    if (channel->num_voices < V2_NUM_VOICES) {
        while (index < channel->num_voices && channel->voices[index].active)
            index++;
        if (index == channel->num_voices)
            channel->num_voices++;
    } else {
        f32 level = 1e30f;
        for (u32 i = 0; i < V2_NUM_VOICES; i++) {
            if (channel->voices[i].level < level) {
                level = channel->voices[i].level;
                index = i;
            }
        }
    }

    V2EchoVoice* voice = &channel->voices[index];
    voice->active = false;
    voice->recording = false;
    voice->silent_ticks = 0;
    voice->num_records = 0;
    voice->read_pos = 0;
    if (info && info->echo_interval != 0 && info->echo_volume != 0) {
        voice->level = (f32)info->echo_volume / 63.0f;
        voice->decay = (f32)info->echo_decay / 15.0f;
        voice->on_ticks = info->echo_flags & 1;
        voice->interval = voice->counter = info->echo_interval;
        voice->active = voice->recording = true;
    }
}

static void v2_echo_update(const PreTrackerV2* v2, V2Channel* channel, const u8* cell, u8 on_ticks) {
    for (u32 i = 0; i < channel->num_voices; i++) {
        V2EchoVoice* voice = &channel->voices[i];
        if (voice->on_ticks == on_ticks && voice->active && voice->counter != 0)
            voice->counter--;
    }

    bool can_start = true;
    if (!on_ticks) {
        u8 note = cell ? cell[0] & PITCH_CTRL_NOTE_MASK : 0;
        if (note != 0 && note != NOTE_OFF_PITCH) {
            u32 inst = ((cell[0] >> 3) & 0x10) + (cell[1] >> 4);
            v2_echo_new_note(channel, inst != 0 ? &v2->instruments[inst - 1] : channel->info);
        }
        if (channel->current_voice >= 0) {
            const V2EchoVoice* voice = &channel->voices[channel->current_voice];
            if (voice->read_pos >= voice->num_records)
                v2_echo_stop(channel);
        }
        can_start = !cell || (cell[0] == 0 && cell[1] == 0 && cell[2] == 0 && cell[3] == 0);
    }

    if (can_start && channel->current_voice < 0) {
        i32 best = -1;
        for (i32 i = 0; i < channel->num_voices; i++) {
            const V2EchoVoice* voice = &channel->voices[i];
            if (voice->on_ticks != on_ticks || !voice->active || voice->counter != 0 || voice->num_records == 0)
                continue;
            if (!on_ticks && (voice->recording || channel->adsr_level >= voice->level))
                continue;
            if (best < 0 || voice->level > channel->voices[best].level)
                best = i;
        }
        if (best >= 0) {
            V2EchoVoice* voice = &channel->voices[best];
            channel->current_voice = (i8)best;
            voice->read_pos = 0;
            voice->counter = voice->interval;
            v2_echo_stop_recording(channel);
        }
    }

    for (i32 i = 0; i < channel->num_voices; i++) {
        V2EchoVoice* voice = &channel->voices[i];
        if (voice->on_ticks == on_ticks && voice->active && voice->counter == 0) {
            voice->counter = voice->interval;
            if (i != channel->current_voice && !voice->recording)
                v2_echo_decay(voice);
        }
    }
}

static void v2_echo_output(V2Channel* channel) {
    OutputChannelData* out = &channel->out;
    if (channel->current_voice >= 0) {
        V2EchoVoice* voice = &channel->voices[channel->current_voice];
        if (voice->read_pos >= voice->num_records) {
            v2_echo_stop(channel);
            return;
        }
        const V2EchoRecord* record = &voice->records[voice->read_pos++];
        u32 volume = (u32)((f32)record->volume * voice->level);
        out->period = record->period;
        out->length = record->length;
        out->loop_offset = record->loop_offset;
        out->sam_ptr_offset = record->ptr;
        out->volume = (u8)(volume > MAX_VOLUME ? MAX_VOLUME : volume);
        out->trigger = 0;
        return;
    }

    for (u32 i = 0; i < channel->num_voices; i++) {
        V2EchoVoice* voice = &channel->voices[i];
        if (!voice->recording)
            continue;
        if (voice->num_records >= V2_VOICE_RECORDS) {
            voice->recording = false;
            continue;
        }
        V2EchoRecord* record = &voice->records[voice->num_records++];
        record->period = out->period;
        record->length = out->length;
        record->loop_offset = out->loop_offset;
        record->ptr = out->sam_ptr_offset;
        record->volume = out->volume;
        if (out->volume != 0)
            voice->silent_ticks = 0;
        else if (++voice->silent_ticks >= 2)
            voice->recording = false;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Waves

static void v2_update_subloop(V2Channel* channel) {
    if (channel->subloop_wait > 1) {
        channel->subloop_wait--;
        return;
    }
    const V2Wave* wave = channel->wave_info;
    channel->subloop_wait = wave->subloop_wait;
    i32 delta;
    if (channel->subloop_dir > 0) {
        channel->loop_offset += wave->subloop_step;
        i32 end = channel->loop_offset <= wave->loop_end ? wave->loop_end : wave->used_len;
        delta = end - (channel->loop_offset + wave->subloop_len);
        if (delta > 0)
            return;
        channel->loop_offset += delta;
        channel->subloop_dir = -1;
    } else {
        channel->loop_offset -= wave->subloop_step;
        delta = wave->loop_start - channel->loop_offset;
        if (delta < 0)
            return;
        channel->loop_offset = wave->loop_start;
        channel->subloop_dir = 1;
    }
    if (delta == 0)
        channel->subloop_wait = (u16)(wave->subloop_wait - 1);
}

static u32 v2_get_wave_start(const PreTrackerV2* v2, const V2Channel* channel) {
    return channel->wave < MAX_WAVES ? v2->wave_offsets[channel->wave] : 0;
}

static void v2_trigger_wave(const PreTrackerV2* v2, V2Channel* channel, u32 start, bool is_looping) {
    const V2Wave* wave = channel->wave_info;
    OutputChannelData* out = &channel->out;
    out->trigger = 1;
    out->sam_ptr_offset = v2_get_wave_start(v2, channel) + start;
    if ((i32)start > wave->used_len - 2)
        start = (u16)(wave->used_len - 2);
    out->length = (u16)(wave->used_len - start);
    out->loop_offset = V2_NO_LOOP;
    if (is_looping) {
        out->length = (u16)(wave->loop_end - wave->start_offset);
        out->loop_offset = 0;
    }
}

static void v2_select_wave(const PreTrackerV2* v2, V2Channel* channel, u32 wave_index, bool sync) {
    if (channel->wave_step != 0)
        channel->wave_step_count++;
    wave_index += channel->wave_add + channel->wave_step;
    if (wave_index >= MAX_WAVES)
        wave_index = MAX_WAVES - 1;
    channel->wave = (u16)wave_index;
    channel->wave_add = 0;

    const V2Wave* wave = &v2->waves[wave_index];
    channel->wave_info = wave;
    if (wave->subloop_len != 0 && wave->loop_mode == V2_LOOP_SUBLOOP) {
        channel->out.loop_offset = 0;
        channel->out.trigger = 1;
        channel->out.sam_ptr_offset = v2->wave_offsets[wave_index];
    } else {
        u32 start = wave->start_offset;
        if (channel->wave_offset != 0) {
            start = channel->wave_offset * 128u;
            if (start > wave->used_len)
                start = wave->used_len;
        }
        v2_trigger_wave(v2, channel, start, wave->loop_mode == V2_LOOP_SIMPLE);
        channel->subloop_wait = 2;
    }

    if (wave->loop_mode == V2_LOOP_SUBLOOP) {
        if (sync) {
            channel->subloop_wait = wave->subloop_wait + 1;
            channel->subloop_dir = 1;
            channel->loop_offset = wave->start_offset;
        } else {
            if (channel->loop_offset > wave->used_len)
                channel->subloop_dir = 1;
            channel->subloop_wait = 0;
            channel->loop_offset -= wave->subloop_step;
        }
        if (channel->loop_offset + wave->subloop_len > wave->used_len) {
            channel->subloop_wait = 0;
            v2_update_subloop(channel);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Instruments

static void v2_init_vibrato(V2Vibrato* vibrato, u32 delay, u32 depth, u32 speed) {
    vibrato->pos = 0;
    vibrato->delay = s_v2_vib_delays[delay] + 1;
    vibrato->depth = s_v2_vib_depths[depth];
    vibrato->speed = s_v2_vib_speeds[speed];
}

static i32 v2_update_vibrato(V2Vibrato* vibrato) {
    if (vibrato->delay != 0) {
        if (--vibrato->delay != 0)
            return 0;
        vibrato->speed = (i16)((i16)(vibrato->speed * vibrato->depth) >> 4);
    }
    vibrato->pos += vibrato->speed;
    if (vibrato->pos > vibrato->depth) {
        vibrato->pos = vibrato->depth;
        vibrato->speed = -vibrato->speed;
    }
    if (vibrato->pos < -vibrato->depth) {
        vibrato->pos = -vibrato->depth;
        vibrato->speed = -vibrato->speed;
    }
    return vibrato->pos >> 3;
}

static void v2_restart_adsr(V2Channel* channel) {
    channel->adsr_phase = ADSR_PHASE_ATTACK;
    channel->adsr_level = 0.0f;
}

static u32 v2_update_adsr(V2Channel* channel) {
    switch (channel->adsr_phase) {
        case ADSR_PHASE_ATTACK:
            channel->adsr_level += 1.0f / (channel->adsr_attack * 0.5f + 1.0f);
            if (channel->adsr_level >= 1.0f) {
                channel->adsr_level = 1.0f;
                channel->adsr_phase = channel->adsr_sustain == MAX_VOLUME ? ADSR_PHASE_SUSTAIN : ADSR_PHASE_DECAY;
            }
            break;
        case ADSR_PHASE_DECAY: {
            f32 sustain = channel->adsr_sustain * (1.0f / 64.0f);
            channel->adsr_level *= (f32)pow(channel->adsr_decay * 0.99f / 255.0f, 0.25);
            if (channel->adsr_level <= sustain) {
                channel->adsr_level = sustain;
                channel->adsr_phase = ADSR_PHASE_SUSTAIN;
            }
            break;
        }
        case ADSR_PHASE_RELEASE:
            channel->adsr_level *= (f32)pow(channel->adsr_release * 0.99f / 255.0f, 0.25);
            break;
    }
    i32 volume = (i32)(channel->adsr_level * 64.0f);
    return volume < 0 ? 0 : volume > MAX_VOLUME ? MAX_VOLUME : (u32)volume;
}

static void v2_load_instrument(const PreTrackerV2* v2, V2Channel* channel, u32 inst) {
    const V2InstrumentInfo* info = &v2->instruments[inst - 1];
    if (channel->info != info && channel->wave_step_count > 0) {
        channel->wave_step = 0;
        channel->wave_step_count = 0;
    }
    channel->pitch_pinned = false;
    channel->vibrato_override = false;
    channel->inst_vol_slide = 0;
    channel->porta_dest = 0;
    channel->pat_pitch_slide = 0;
    channel->pat_vol_slide = 0;
    channel->second_inst = 0;
    channel->second_inst_delay = 0;
    channel->wave_offset = 0;
    channel->track_delay_pos = 0xFF;
    channel->wave = V2_NO_WAVE;
    channel->arp_note = 0;
    channel->port_pitch = 0;
    channel->note_pitch = 0;
    channel->inst_pitch_slide = 0;
    channel->pat_vol = MAX_VOLUME;
    channel->loaded_vol = MAX_VOLUME;
    channel->inst_vol = MAX_VOLUME;
    channel->inst_pitch = 0x10;
    channel->step = 0;
    channel->step_speed = 1;
    channel->step_ticks = 0;
    channel->info = info;
    channel->inst = (u8)inst;
    channel->new_inst = (u8)inst;
}

static void v2_start_instrument(V2Channel* channel) {
    const V2InstrumentInfo* info = channel->info;
    channel->loaded_vol = (u16)channel->inst_vol;
    channel->inst_vol_scale = info->volume;
    channel->arp_timer = 0;
    channel->arp_speed = info->arp_speed;
    v2_restart_adsr(channel);
    channel->adsr_attack = info->adsr_attack;
    channel->adsr_decay = info->adsr_decay;
    channel->adsr_sustain = info->adsr_sustain;
    channel->adsr_release = info->adsr_release;
    if (!channel->vibrato_override)
        v2_init_vibrato(&channel->vibrato, info->vibrato_delay, info->vibrato_depth, info->vibrato_speed);
}

static void v2_run_instrument_steps(const PreTrackerV2* v2, V2Channel* channel) {
    const V2InstrumentInfo* info = channel->info;
    const u8* steps = v2->instrument_steps[channel->inst - 1];
    i32 jump_source = -1;
    bool is_previous_linked = false;

    channel->inst_pitch_slide = 0;
    channel->inst_vol_slide = 0;

    // A linked step is executed in the same tick as the next one
    bool is_linked;
    u32 num_executed_steps = 0;
    do {
        i32 step = channel->step;
        if (step >= info->num_steps || num_executed_steps++ > 0xFF) { // the original hangs with an endless linked loop
            channel->step_ticks = 0xFF;
            break;
        }

        const u8* cell = steps + step * V2_CELL_SIZE;
        u8 pitch = cell[0] & PITCH_CTRL_NOTE_MASK;
        u8 data = cell[2];
        is_linked = (cell[0] & 0x80) != 0;
        if (is_linked && jump_source == -1)
            jump_source = step;
        if (!is_previous_linked && pitch != 0) {
            channel->note_pitch = (u16)(pitch * 16 - 16);
            channel->pitch_pinned = (cell[0] & 0x40) != 0;
        }
        is_previous_linked = is_linked;

        switch (cell[1] & 0x0F) {
            case INST_CMD_SELECT_WAVE:
            case INST_CMD_SELECT_WAVE_NOSYNC:
                if ((u8)(data - 1) == channel->wave)
                    break;
                // fall through
            case 0x05: // Select wave, even if it's the current one
                if ((u8)(data - 1) < MAX_WAVES)
                    v2_select_wave(v2, channel, (u8)(data - 1), (cell[1] & 0x0F) != INST_CMD_SELECT_WAVE_NOSYNC);
                break;
            case INST_CMD_SLIDE_UP:
                channel->inst_pitch_slide = data;
                break;
            case INST_CMD_SLIDE_DOWN:
                channel->inst_pitch_slide = -(i16)data;
                break;
            case INST_CMD_ADSR:
                if (data == ADSR_CMD_RELEASE)
                    channel->adsr_phase = ADSR_PHASE_RELEASE;
                else if (data == ADSR_CMD_RESTART)
                    v2_restart_adsr(channel);
                break;
            case INST_CMD_VOLUME_SLIDE:
                channel->inst_vol_slide = (data & 0x0F) ? -(i16)data : data >> 4;
                break;
            case INST_CMD_JUMP_TO_STEP:
                if (data < step && (jump_source == -1 || data < jump_source)) {
                    channel->step = (i8)(data - 1);
                    jump_source = -1;
                    is_linked = true;
                }
                break;
            case INST_CMD_SET_VOLUME:
                channel->inst_vol = data > MAX_VOLUME ? MAX_VOLUME : data;
                break;
            case INST_CMD_USE_PAT_ARP: {
                u8 note = (data & 3) ? channel->arp_notes[(data & 3) - 1] : 0;
                if ((data >> 4) == 0) {
                    if (note != 0 || (data & 3) == 0)
                        channel->arp_note = note;
                    else
                        is_linked = true; // skip the unused notes
                } else if ((data >> 4) == 1)
                    channel->arp_note = note;
                break;
            }
            case INST_CMD_SET_SPEED:
                channel->step_speed = data ? data : 0xFF;
                break;
        }
        channel->step++;
    } while (is_linked);
    channel->step_ticks += channel->step_speed;
}

static void v2_update_instrument(const PreTrackerV2* v2, V2Channel* channel) {
    if (!channel->info)
        return;

    channel->inst_pitch = (i16)(channel->inst_pitch + channel->inst_pitch_slide + channel->pat_pitch_slide);
    if (channel->inst_pitch > 0x240)
        channel->inst_pitch = 0x240;
    channel->inst_vol += channel->inst_vol_slide;
    if (channel->inst_vol < 0)
        channel->inst_vol = 0;
    else if (channel->inst_vol > MAX_VOLUME)
        channel->inst_vol = MAX_VOLUME;

    if (channel->step_ticks == 0)
        v2_run_instrument_steps(v2, channel);

    if (channel->wave == V2_NO_WAVE) {
        u8 wave = channel->info->default_wave - 1;
        if (wave < MAX_WAVES)
            v2_select_wave(v2, channel, wave, true);
    }
    if (channel->step_ticks != 0xFF)
        channel->step_ticks--;
}

// Play the pattern arpeggio when the instrument doesn't do it
static void v2_update_auto_arpeggio(const PreTrackerV2* v2, V2Channel* channel) {
    if (channel->info) {
        const u8* steps = v2->instrument_steps[channel->inst - 1];
        for (u32 i = 0; i < channel->info->num_steps; i++, steps += V2_CELL_SIZE) {
            if ((steps[1] & 0x0F) == INST_CMD_USE_PAT_ARP && steps[2] < 0x20)
                return;
        }
    }
    if (channel->arp_timer != 0) {
        channel->arp_timer--;
        return;
    }
    channel->arp_timer = channel->arp_speed;
    for (u32 i = 0; i < 4; i++) {
        if (channel->arp_index == 0) {
            channel->arp_note = 0;
            channel->arp_index = 1;
            return;
        }
        u8 note = channel->arp_notes[channel->arp_index - 1];
        channel->arp_index = (channel->arp_index + 1) & 3;
        if (note != 0) {
            channel->arp_note = note;
            return;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Patterns

static void v2_set_position(PreTrackerV2* v2, i32 position) {
    v2->position = position < v2->num_positions ? (u16)position : v2->restart_position;
}

static void v2_update_speed(PreTrackerV2* v2) {
    v2->ticks = v2->speed;
    if (v2->speed > MAX_SPEED)
        v2->ticks = (v2->row & 1) ? v2->speed & 0x0F : v2->speed >> 4;
}

static const u8* v2_get_cell(const PreTrackerV2* v2, const u8* track) {
    if (track[0] == 0 || v2->row >= v2->num_steps)
        return NULL;
    return v2->patterns + ((track[0] - 1u) * v2->num_steps + v2->row) * V2_CELL_SIZE;
}

static void v2_update_pattern_effects(const PreTrackerV2* v2, V2Channel* channel) {
    if (channel->release_delay > 0 && --channel->release_delay == 0)
        channel->adsr_phase = ADSR_PHASE_RELEASE;

    if (channel->second_inst != 0) {
        if (channel->second_inst_delay == 0) {
            u16 pitch = channel->port_pitch;
            v2_load_instrument(v2, channel, channel->second_inst);
            channel->port_pitch = pitch;
        } else {
            channel->second_inst_delay--;
        }
    }

    if (channel->porta_dest != 0) {
        bool is_reached;
        if ((i16)channel->port_pitch < channel->porta_dest) {
            channel->port_pitch += channel->porta_speed;
            is_reached = (i16)channel->port_pitch > channel->porta_dest;
        } else {
            channel->port_pitch -= channel->porta_speed;
            is_reached = (i16)channel->port_pitch < channel->porta_dest;
        }
        if (is_reached) {
            channel->port_pitch = channel->porta_dest;
            channel->porta_dest = 0;
        }
    }

    if (channel->pat_vol_slide != 0) {
        i16 volume = (i16)(channel->pat_vol + channel->pat_vol_slide);
        channel->pat_vol = volume < 0 ? 0 : volume > MAX_VOLUME ? MAX_VOLUME : (u16)volume;
    }
}

static void v2_play_cell(PreTrackerV2* v2, PlayerState* player, u32 channel_index, const u8* cell, i8 transpose) {
    V2Channel* channel = &v2->channels[channel_index];
    u8 note = cell[0] & PITCH_CTRL_NOTE_MASK;
    u8 inst = ((cell[0] >> 3) & 0x10) + (cell[1] >> 4);
    bool has_arp = (cell[0] & PITCH_CTRL_HAS_ARP) != 0;
    u8 cmd = cell[1] & 0x0F;
    u8 data = cell[2];
    u8 second_inst = 0;

    if (inst != 0 && note == 0) {
        channel->pat_vol = (u8)channel->loaded_vol;
        if (channel->info == &v2->instruments[inst - 1])
            v2_restart_adsr(channel);
    }

    channel->vibrato_override = false;
    if (has_arp) {
        if (cmd != 0 || data != 0) {
            channel->arp_notes[0] = cmd;
            channel->arp_notes[1] = data >> 4;
            channel->arp_notes[2] = data & 0x0F;
        }
    } else if (cmd == PAT_CMD_PLAY_2ND_INST) {
        if (data != 0) {
            second_inst = inst;
            inst = data & 0x0F;
            if (note == 0)
                note = 1;
        }
    } else if (cmd == 0x06) { // Add to the index of the next wave
        if (data != 0)
            channel->wave_add = data;
    } else if (cmd == 0x07) { // Add to the index of the waves until the next instrument
        channel->wave_step = data;
        if (data == 0)
            channel->wave_step_count = 0;
    }

    bool is_portamento = !has_arp && cmd == PAT_CMD_TONE_PORTAMENTO;
    if (note != 0) {
        if (inst != 0 && !is_portamento)
            v2_load_instrument(v2, channel, inst);
        u16 pitch = (u16)((note + transpose) * 16);
        if (!has_arp)
            memset(channel->arp_notes, 0, sizeof(channel->arp_notes));
        if (is_portamento) {
            channel->porta_dest = pitch + 0x10;
            channel->port_pitch += channel->inst_pitch;
            channel->inst_pitch = 0;
            if (data != 0)
                channel->porta_speed = data;
        } else {
            channel->port_pitch = pitch;
            channel->inst_pitch = 0x10;
            channel->porta_dest = 0;
        }
    }

    if (cell[3] & 1)
        channel->release_delay = 1;
    if (second_inst != 0) {
        channel->second_inst = second_inst;
        channel->second_inst_delay = data >> 4;
    }
    channel->pat_vol_slide = 0;
    channel->pat_pitch_slide = 0;
    if (has_arp)
        return;

    switch (cmd) {
        case PAT_CMD_SLIDE_UP:
            channel->pat_pitch_slide = channel->last_pitch_slide = data;
            break;
        case PAT_CMD_SLIDE_DOWN:
            channel->pat_pitch_slide = channel->last_pitch_slide = -(i16)data;
            break;
        case PAT_CMD_SET_VIBRATO:
            v2_init_vibrato(&channel->vibrato, 0, data & 0x0F, data >> 4);
            channel->vibrato_override = true;
            break;
        case PAT_CMD_TRACK_DELAY:
            if (channel_index == NUM_CHANNELS - 1)
                break;
            for (u32 i = 0; i < MAX_TRACK_DELAY; i++)
                channel[1].track_delay_buffer[i].volume = 0;
            if (data != 0) {
                channel->track_delay = (data & 0x0F) * 2;
                channel->track_delay_vol = data >> 4;
            } else {
                channel->track_delay = 0xFF;
            }
            break;
        case 0x08: // Volume ramp + last pitch slide
            if (channel->last_pitch_slide != 0)
                channel->pat_pitch_slide = channel->last_pitch_slide;
            // fall through
        case PAT_CMD_VOLUME_RAMP:
            if (data != 0)
                channel->pat_vol_slide = (data & 0x0F) ? -(i16)data : data >> 4;
            break;
        case PAT_CMD_SET_WAVE_OFFSET:
            channel->wave_offset = data;
            break;
        case PAT_CMD_POSITION_JUMP:
            v2->position_jump = (i8)data;
            break;
        case PAT_CMD_SET_VOLUME:
            channel->pat_vol = data > MAX_VOLUME ? MAX_VOLUME : data;
            break;
        case PAT_CMD_PATTERN_BREAK:
            v2->pattern_break = (i8)data;
            break;
        case PAT_CMD_SET_SPEED:
            v2->speed = data;
            v2_update_speed(v2);
            v2->playing = data != 0;
            if (!v2->playing)
                player->songend_detected = 1;
            break;
    }
}

static void v2_update_patterns(PreTrackerV2* v2, PlayerState* player) {
    for (u32 i = 0; i < NUM_CHANNELS; i++) {
        V2Channel* channel = &v2->channels[i];
        const u8* track = v2->positions + (v2->position * NUM_CHANNELS + i) * 2;
        const u8* cell = v2_get_cell(v2, track);
        v2_echo_update(v2, channel, cell, 1);
        v2_update_pattern_effects(v2, channel);

        bool is_cell_pending = channel->note_delay >= 0;
        if (channel->note_delay > 0) {
            if (--channel->note_delay > 0)
                continue;
            channel->note_delay = -1;
        }
        if (is_cell_pending && cell) {
            v2_echo_update(v2, channel, cell, 0);
            if ((cell[1] & 0x0F) == PAT_CMD_EXTENDED && channel->note_delay == 0) {
                u8 ext_cmd = cell[2] >> 4;
                if (ext_cmd == PAT_EXT_NOTE_DELAY && v2->speed != 0) {
                    channel->note_delay = cell[2] & 0x0F;
                    continue;
                }
                if (ext_cmd == PAT_EXT_NOTE_OFF_DELAY)
                    channel->note_off_delay = cell[2] & 0x0F;
            }
            channel->note_delay = -1;
            v2_play_cell(v2, player, i, cell, (i8)track[1]);
        }

        // The next channel is overridden by the track delay
        if (channel->track_delay != 0)
            i++;
    }

    if (--v2->ticks != 0)
        return;

    // Next row
    for (u32 i = 0; i < NUM_CHANNELS; i++)
        v2->channels[i].note_delay = 0;

    const u16 previous_position = v2->position;
    bool is_row_set = false;
    if (v2->pattern_break >= 0) {
        v2->row = (u8)(v2->pattern_break >= v2->num_steps - 1 ? v2->num_steps - 1 : v2->pattern_break);
        v2_set_position(v2, v2->position + 1);
        v2->pattern_break = -1;
        is_row_set = true;
    }
    if (v2->position_jump >= 0) {
        v2->row = 0;
        v2_set_position(v2, v2->position_jump);
        v2->position_jump = -1;
        is_row_set = true;
    }
    if (v2->row >= v2->num_steps - 1) {
        v2->row = 0;
        v2_set_position(v2, v2->position + 1);
        is_row_set = true;
    } else if (!is_row_set) {
        v2->row++;
    }
    if (is_row_set && v2->position <= previous_position)
        player->songend_detected = 1;
    v2_update_speed(v2);
}

// ---------------------------------------------------------------------------------------------------------------------
// Output

static void v2_update_volume(V2Channel* channel) {
    u32 volume = v2_update_adsr(channel);
    if (channel->note_off_delay != 0 && --channel->note_off_delay == 0) {
        channel->adsr_level = 0.0f;
        channel->adsr_phase = ADSR_PHASE_RELEASE;
    }
    volume = (volume * (u16)channel->inst_vol) >> 6;
    volume = (volume * channel->pat_vol) >> 6;
    channel->out.volume = (u8)((volume * channel->inst_vol_scale) >> 6);
}

static void v2_update_wave(const PreTrackerV2* v2, V2Channel* channel) {
    const V2Wave* wave = channel->wave_info;
    bool has_offset = channel->wave_offset != 0 && wave->allow_9xx;
    if (wave->loop_mode == V2_LOOP_NONE) {
        if (has_offset) {
            v2_trigger_wave(v2, channel, channel->wave_offset * 128u, false);
            channel->wave_offset = 0;
        }
    } else if (wave->loop_mode == V2_LOOP_SIMPLE) {
        // the start of the wave has been triggered, setup the loop
        if (channel->subloop_wait != 0 && --channel->subloop_wait == 0) {
            channel->out.length = (u16)(wave->loop_end - wave->loop_start);
            channel->out.loop_offset = wave->loop_start;
            channel->out.sam_ptr_offset = v2_get_wave_start(v2, channel);
        }
    } else {
        if (has_offset) {
            channel->loop_offset = channel->wave_offset * 128;
            channel->loop_offset += channel->subloop_dir > 0 ? -(i32)wave->subloop_step : wave->subloop_step;
            channel->subloop_wait = 1;
            channel->wave_offset = 0;
        }
        v2_update_subloop(channel);
        channel->out.length = wave->subloop_len;
        channel->out.loop_offset = (u16)channel->loop_offset;
        channel->out.sam_ptr_offset = v2_get_wave_start(v2, channel);
    }
}

static void v2_restart_wave_loop(const PreTrackerV2* v2, V2Channel* channel, u16 last_trigger_len) {
    const V2Wave* wave = channel->wave_info;
    channel->out.sam_ptr_offset = v2_get_wave_start(v2, channel);
    if (wave->loop_mode == V2_LOOP_SIMPLE) {
        channel->out.length = (u16)(wave->loop_end - wave->loop_start);
        channel->out.loop_offset = wave->loop_start;
        channel->last_trigger_len = last_trigger_len;
    } else {
        channel->out.length = (u16)(wave->used_len - wave->start_offset);
    }
}

// Convert the pitch to a period, with the help of the high octave samples
static void v2_update_pitch(const PreTrackerV2* v2, V2Channel* channel, i16 pitch) {
    const V2Wave* wave = channel->wave_info;
    OutputChannelData* out = &channel->out;
    u32 wave_start = v2_get_wave_start(v2, channel);

    if (pitch > 0x21F) {
        u32 note = (u32)((pitch - ((pitch - 0x21F) / 0xC0 + 1 <= 2 ? 0x21F : 0x241)) >> 4);
        u32 octave = note < NOTES_IN_OCTAVE ? 1 : note < 8 * NOTES_IN_OCTAVE ? 2 : 0; // the original table has 8 octaves, followed by zeros
        u16 octave_len = wave->used_len;
        bool is_offset_needed = true;
        if (out->loop_offset != V2_NO_LOOP && wave->loop_mode == V2_LOOP_SUBLOOP) {
            out->loop_offset >>= octave;
        } else {
            u32 octave_start = wave_start;
            for (u32 i = 0; i < octave; i++) {
                octave_start += octave_len;
                octave_len >>= 1;
            }
            is_offset_needed = out->sam_ptr_offset < octave_start || out->sam_ptr_offset > octave_start + octave_len / 2;
            if (is_offset_needed) {
                v2_restart_wave_loop(v2, channel, 0);
                if (out->loop_offset != V2_NO_LOOP)
                    out->loop_offset >>= octave;
            }
        }
        if (is_offset_needed) {
            out->length >>= octave;
            octave_len = wave->used_len;
            for (u32 i = 0; i < octave; i++) {
                out->sam_ptr_offset += octave_len;
                octave_len >>= 1;
            }
        }
        pitch -= (i16)(note < NOTES_IN_OCTAVE ? 12 * 16 : note < 2 * NOTES_IN_OCTAVE ? 24 * 16 : 36 * 16);
        if (pitch > 0x231)
            pitch = 0x231;
    } else {
        if (pitch < 0)
            pitch = 0;
        if (wave->loop_mode != V2_LOOP_SUBLOOP && out->sam_ptr_offset - wave_start >= wave->used_len)
            v2_restart_wave_loop(v2, channel, 0xFFFF);
    }

    if (out->trigger && out->loop_offset != V2_NO_LOOP) {
        out->sam_ptr_offset += out->loop_offset;
        out->loop_offset = 0;
    }
    if (channel->last_trigger_len != 0xFFFF && channel->last_trigger_len != out->length) {
        out->trigger = 1;
        channel->last_trigger_len = out->length;
    }
    out->period = v2->period_table[pitch];
}

// Copy the output in the delay line of the next channel
static void v2_record_track_delay(V2Channel* channel) {
    V2Channel* next = channel + 1;
    if (channel->track_delay == 0xFF) {
        channel->track_delay = 0;
        next->pat_vol = 0;
        next->track_delay = 0;
        next->track_delay_pos = 0xFF;
        next->out.volume = 0;
        next->out.trigger = 0;
        return;
    }
    u8 previous_delay = next->track_delay;
    next->track_delay = channel->track_delay;
    next->track_delay_pos = (next->track_delay_pos + 1) % MAX_TRACK_DELAY;
    OutputChannelData* entry = &next->track_delay_buffer[next->track_delay_pos];
    *entry = channel->out;
    entry->volume = (u8)((channel->track_delay_vol * entry->volume) >> 4);
    if (previous_delay == 0)
        entry->trigger = 1;
}

static void v2_play_track_delay(V2Channel* channel) {
    OutputChannelData* entry = &channel->track_delay_buffer[(channel->track_delay_pos - channel->track_delay) & (MAX_TRACK_DELAY - 1)];
    channel->out = *entry;
    entry->volume = 0;
}

static void v2_update_channels(PreTrackerV2* v2) {
    for (u32 i = 0; i < NUM_CHANNELS; i++) {
        V2Channel* channel = &v2->channels[i];
        v2_update_instrument(v2, channel);
        v2_update_auto_arpeggio(v2, channel);
        if (channel->new_inst != 0) {
            v2_start_instrument(channel);
            channel->new_inst = 0;
        }
        v2_update_volume(channel);
        v2_update_wave(v2, channel);

        u16 pitch = channel->pitch_pinned ? 0x10 : (u16)(channel->arp_note * 16 + channel->port_pitch);
        pitch = (u16)(pitch + channel->note_pitch + channel->inst_pitch - 0x20 + v2_update_vibrato(&channel->vibrato));
        v2_update_pitch(v2, channel, (i16)pitch);
        if (channel->wave == V2_NO_WAVE) {
            // instrument without any wave
            channel->out.sam_ptr_offset = 0;
            channel->out.length = 2;
            channel->out.loop_offset = V2_NO_LOOP;
        }
        v2_echo_output(channel);

        if (channel->track_delay != 0 && i < NUM_CHANNELS - 1) {
            v2_record_track_delay(channel);
            v2_play_track_delay(channel + 1);
            i++;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Interface

static void v2_reset(PreTrackerV2* v2) {
    v2->position = 0;
    v2->row = 0;
    v2->pattern_break = -1;
    v2->position_jump = -1;
    v2->speed = 6;
    v2->ticks = 6;
    v2->playing = true;

    memset(v2->channels, 0, sizeof(v2->channels));
    for (u32 i = 0; i < NUM_CHANNELS; i++) {
        V2Channel* channel = &v2->channels[i];
        channel->last_trigger_len = 0xFFFF;
        channel->pat_vol = MAX_VOLUME;
        channel->track_delay_pos = 0xFF;
        channel->wave_info = &v2->waves[0];
        channel->adsr_phase = ADSR_PHASE_RELEASE;
        channel->current_voice = -1;
        channel->subloop_wait = 0xFFFF;
        channel->subloop_dir = 1;
        channel->out.length = 2;
        channel->out.period = 0x7B;
        channel->out.trigger = 1;
        for (u32 j = 0; j < MAX_TRACK_DELAY; j++)
            channel->track_delay_buffer[j].period = 1;
    }
}

PreTrackerV2* pretracker_v2_create(PlayerState* player, SongState* song, const u8* data, u32 size, f32** sample_buffer) {
    PreTrackerV2* v2 = (PreTrackerV2*)calloc(1, sizeof(PreTrackerV2));
    if (!v2)
        return NULL;

    memset(song, 0, sizeof(*song));
    u32 sample_buffer_size = v2_parse(v2, song, data, size);
    f32* buffer = sample_buffer_size ? (f32*)calloc(sample_buffer_size, sizeof(f32)) : NULL;
    if (!buffer || !v2_generate_waves(v2, buffer, sample_buffer_size)) {
        free(buffer);
        free(v2);
        return NULL;
    }

    for (u32 i = 0; i < 36; i++) {
        i32 period = s_v2_periods[i] * 65536;
        i32 delta = (s_v2_periods[i + 1] * 65536 - period) >> 4;
        for (u32 j = 0; j < 16; j++, period += delta)
            v2->period_table[i * 16 + j] = (u16)(period >> 16);
    }
    v2->period_table[36 * 16] = s_v2_periods[36];

    memset(player, 0, sizeof(*player));
    player->my_song = song;
    player->sample_buffer_ptr = buffer;
    player->v2 = v2;
    *sample_buffer = buffer;
    v2_reset(v2);
    return v2;
}

void pretracker_v2_destroy(PreTrackerV2* v2) {
    free(v2);
}

void pretracker_v2_start(PlayerState* player, SongState* song, int subsong) {
    v2_select_subsong(player->v2, song, subsong);
    v2_reset(player->v2);
    song->curr_pat_pos = 0;
    player->songend_detected = 0;
}

void pretracker_v2_tick(PlayerState* player) {
    PreTrackerV2* v2 = player->v2;
    if (!v2->playing) // stopped by the song, so loop it
        v2_reset(v2);
    v2_update_patterns(v2, player);
    v2_update_channels(v2);

    player->my_song->curr_pat_pos = v2->position;
    for (u32 i = 0; i < NUM_CHANNELS; i++) {
        player->channeldata[i].out = v2->channels[i].out;
        v2->channels[i].out.trigger = 0;
    }
}

bool pretracker_v2_get_cell(const PreTrackerV2* v2, u8 track, u8 row, PreTrackCell* cell) {
    if (track == 0 || track > v2->max_pattern || row >= v2->num_steps)
        return false;
    const u8* data = v2->patterns + ((track - 1u) * v2->num_steps + row) * V2_CELL_SIZE;
    cell->note = data[0] & PITCH_CTRL_NOTE_MASK;
    if (cell->note == 0 && (data[3] & 1))
        cell->note = NOTE_OFF_PITCH;
    cell->instrument = ((data[0] >> 3) & 0x10) + (data[1] >> 4);
    cell->has_arpeggio = (data[0] & PITCH_CTRL_HAS_ARP) != 0;
    cell->effect_cmd = cell->has_arpeggio ? 0 : data[1] & 0x0F;
    cell->effect_data = data[2];
    return true;
}

void pretracker_v2_get_playback_state(const PreTrackerV2* v2, PrePlaybackState* state) {
    state->position = v2->position;
    state->row = v2->row;
    state->speed = v2->speed;
    if (v2->speed > MAX_SPEED)
        state->speed = (v2->row & 1) ? v2->speed & 0x0F : v2->speed >> 4;
    state->ticks_remaining = v2->ticks;
    for (u32 i = 0; i < NUM_CHANNELS; i++) {
        const V2Channel* channel = &v2->channels[i];
        const u8* track = v2->positions + (v2->position * NUM_CHANNELS + i) * 2;
        state->channels[i].track_num = track[0];
        state->channels[i].pitch_shift = (i8)track[1];
        state->channels[i].instrument = channel->inst;
        state->channels[i].volume = (u8)channel->pat_vol;
        state->channels[i].wave = channel->wave < MAX_WAVES ? (u8)(channel->wave + 1) : 0;
        state->channels[i].adsr_phase = (u8)channel->adsr_phase;
    }
}
