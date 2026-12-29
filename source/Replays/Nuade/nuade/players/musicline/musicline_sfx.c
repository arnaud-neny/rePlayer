// SPDX-License-Identifier: MIT
// Musicline mixer voice (MlSfx) operations.

#include "musicline_internal.h"
#include <assert.h>
#include <stdlib.h>

void ml_sfx_reset_state(MlSfx* sfx) {
    sfx->song_speed = 0;
    sfx->old_surround_l = 0.0f;
    sfx->old_surround_r = 0.0f;
    sfx->surround = 0.0f;
    sfx->sample_rate = ML_INTERNAL_RATE;
    sfx->surround_delay = (i32)((ML_INTERNAL_RATE / 1000.0) * 5.0);
    sfx->octave = 1;
    sfx->sample = -1;
    sfx->data = nullptr;
    sfx->mix_buf = nullptr;
    sfx->owns_mix_buf = false;
    sfx->mix_buf_samples = 0;
    sfx->mix_buf_channels = 1;
    sfx->surround_buf = nullptr;
    sfx->surround_buf_samples = 0;
    sfx->owns_surround_buf = false;
    sfx->pos = 0;
    sfx->add_pos = 0.0f;
    sfx->pitch = 1.0f;
    sfx->period = 65535;
    sfx->volume = 0.0f;
    sfx->old_volume = 0.0f;
    sfx->volume_int = 0;
    sfx->pan = 0.5f;
    sfx->loop_start = -1;
    sfx->loop_len = 0;
    sfx->looping = false;
    sfx->size = 0;
    sfx->is_new = false;
    sfx->mix = false;
    sfx->new_note = false;
    sfx->echo_len = 0;
    sfx->old_echo_len = 0;
    sfx->echo_pos = 0;
    sfx->echo_amp = 0.0f;
    sfx->rev_amp = 0.0f;
    sfx->pan_size = 1.0f;
    sfx->pan_up = true;
    sfx->rev_size = 1000;
    sfx->old_rev = false;
    sfx->rev = false;
    sfx->stereo_sep = 1.0f;
    sfx->echo_max_samples = 0;
    sfx->echo = nullptr;
    sfx->owns_echo = false;
}

void ml_sfx_init(MlSfx* sfx, i32 size, bool echo, bool stereo) {
    ml_sfx_reset_state(sfx);

    if (echo) {
        sfx->echo_max_samples = sfx->sample_rate * 2 * 5;
        sfx->echo = (f32*)calloc((size_t)sfx->echo_max_samples, sizeof(f32));
        sfx->owns_echo = (sfx->echo != nullptr);
    } else {
        sfx->echo_max_samples = 0;
        sfx->echo = nullptr;
        sfx->owns_echo = false;
    }

    sfx->surround_buf_samples = ML_DEFAULT_SURROUND_BUFF_SAMPLES;
    sfx->surround_buf = (f32*)calloc((size_t)sfx->surround_buf_samples, sizeof(f32));
    sfx->owns_surround_buf = (sfx->surround_buf != nullptr);

    sfx->mix_buf_channels = stereo ? 2 : 1;

    if (size != 0) {
        sfx->mix_buf_samples = size * sfx->mix_buf_channels;
        sfx->size = (u32)sfx->mix_buf_samples;
        sfx->is_new = true;
        sfx->mix_buf = (f32*)calloc((size_t)sfx->mix_buf_samples, sizeof(f32));
        sfx->owns_mix_buf = (sfx->mix_buf != nullptr);
    }

    sfx->inited = true;
}

void ml_sfx_release_buffers(MlSfx* sfx) {
    if (sfx->owns_mix_buf) {
        free(sfx->mix_buf);
    }
    if (sfx->owns_surround_buf) {
        free(sfx->surround_buf);
    }
    if (sfx->owns_echo) {
        free(sfx->echo);
    }
}

void ml_sfx_reset(MlSfx* sfx) {
    ml_sfx_release_buffers(sfx);
    ml_sfx_reset_state(sfx);
    sfx->inited = false;
}

void ml_sfx_clear(MlSfx* sfx) {
    if (sfx->is_new && sfx->mix_buf != nullptr && sfx->owns_mix_buf) {
        memset(sfx->mix_buf, 0, sizeof(f32) * (size_t)sfx->mix_buf_samples);
    }
    if (sfx->echo != nullptr) {
        memset(sfx->echo, 0, sizeof(f32) * (size_t)sfx->echo_max_samples);
    }
    if (sfx->surround_buf != nullptr) {
        memset(sfx->surround_buf, 0, sizeof(f32) * (size_t)sfx->surround_buf_samples);
    }
    sfx->sample = -1;
    sfx->pos = 0;
    sfx->looping = false;
    sfx->add_pos = 0.0f;
    sfx->pitch = 1.0f;
    sfx->period = 65535;
    sfx->volume = 0.0f;
    sfx->old_volume = 0.0f;
    sfx->volume_int = 0;
    sfx->pan = 0.5f;
    sfx->echo_pos = 0;
    sfx->echo_amp = 0.0f;
    sfx->rev_amp = 0.0f;
    sfx->pan_size = 1.0f;
    sfx->pan_up = true;
    sfx->rev_size = 1000;
    sfx->old_rev = false;
    sfx->rev = false;
    sfx->old_surround_l = 0.0f;
    sfx->old_surround_r = 0.0f;
    sfx->surround = 0.0f;
    sfx->octave = 1;
}

// Copy values without transferring buffer ownership or overwriting stereo_sep.
void ml_sfx_copy_values(MlSfx* dst, const MlSfx* src) {
    if (dst == src) {
        return;
    }

    dst->song_speed = src->song_speed;
    dst->old_pan_l = src->old_pan_l;
    dst->old_pan_r = src->old_pan_r;
    dst->type = src->type;
    dst->add_pos = src->add_pos;
    dst->is_new = src->is_new;
    dst->sample = src->sample;
    dst->volume = src->volume;
    dst->old_volume = src->old_volume;
    dst->volume_int = src->volume_int;
    dst->pan = src->pan;
    dst->pan_up = src->pan_up;
    dst->pan_size = src->pan_size;
    dst->pos = src->pos;
    dst->pitch = src->pitch;
    dst->period = src->period;
    dst->loop_start = src->loop_start;
    dst->loop_len = src->loop_len;
    dst->looping = src->looping;
    dst->size = src->size;
    dst->mix = src->mix;
    dst->new_note = src->new_note;
    dst->rev = src->rev;
    dst->old_rev = src->old_rev;
    dst->echo_len = src->echo_len;
    dst->old_echo_len = src->old_echo_len;
    dst->echo_pos = src->echo_pos;
    dst->echo_amp = src->echo_amp;
    dst->rev_amp = src->rev_amp;
    dst->rev_size = src->rev_size;
    dst->octave = src->octave;
    dst->surround = src->surround;
    dst->surround_delay = src->surround_delay;
    dst->old_surround_l = src->old_surround_l;
    dst->old_surround_r = src->old_surround_r;

    dst->data = src->data;
    if (!dst->owns_mix_buf) {
        dst->mix_buf = src->mix_buf;
        dst->mix_buf_samples = src->mix_buf_samples;
        dst->mix_buf_channels = src->mix_buf_channels;
    }
    if (!dst->owns_echo) {
        dst->echo = src->echo;
    }
    if (!dst->owns_surround_buf) {
        dst->surround_buf = src->surround_buf;
        dst->surround_buf_samples = src->surround_buf_samples;
    }
    dst->inited = false;
}

u32 ml_sfx_wrap_pos(const MlSfx* sfx) {
    if (!sfx->looping || sfx->loop_start < 0) {
        return sfx->size;
    }
    const u32 start = (u32)sfx->loop_start;
    const u32 end = start + sfx->loop_len;
    if (end <= start || end > sfx->size) {
        return sfx->size;
    }
    return end;
}

void ml_sfx_set_reverb_len(MlSfx* sfx, u32 len) {
    if (len == 0) {
        sfx->old_echo_len = sfx->echo_len;
        sfx->echo_len = 0;
        sfx->rev = true;
    } else {
        sfx->echo_len = len;
        sfx->rev = true;
    }
}

void ml_sfx_set_echo_len(MlSfx* sfx, u32 len) {
    if (len == 0) {
        sfx->old_echo_len = sfx->echo_len;
        sfx->echo_len = 2;
        sfx->old_rev = sfx->rev;
        sfx->rev = false;
    } else {
        sfx->echo_len = len;
        sfx->rev = false;
    }
}

bool ml_sfx_mix(MlSfx* sfx, MlSfx* dst) {
    sfx->song_speed = dst->song_speed;
    if (!sfx->mix) {
        return false;
    }
    if (sfx->mix_buf == nullptr || dst->mix_buf == nullptr) {
        return false;
    }

    const f32 sep = sfx->stereo_sep;
    const f32 main_gain = 0.5f + 0.5f * sep;
    const f32 cross_gain = 0.5f - 0.5f * sep;
    const bool is_left_channel = (sfx->pan < 0.5f);

    u32 frames = sfx->song_speed;
    const u32 src_frames = (u32)(sfx->mix_buf_samples / (sfx->mix_buf_channels > 0 ? sfx->mix_buf_channels : 1));
    const u32 dst_frames = (u32)(dst->mix_buf_samples / (dst->mix_buf_channels > 0 ? dst->mix_buf_channels : 1));
    const u32 max_frames = src_frames < dst_frames ? src_frames : dst_frames;
    assert(frames <= max_frames && "mix buffers too small for this tick");
    if (frames > max_frames) {
        frames = max_frames;
    }

    for (u32 i = 0; i < frames; i++) {
        const f32 sample = sfx->mix_buf[i];
        if (is_left_channel) {
            dst->mix_buf[i * 2] += sample * main_gain;
            dst->mix_buf[i * 2 + 1] += sample * cross_gain;
        } else {
            dst->mix_buf[i * 2] += sample * cross_gain;
            dst->mix_buf[i * 2 + 1] += sample * main_gain;
        }
    }

    return true;
}

bool ml_sfx_store_mix(MlSfx* sfx, MlSfx* dst, i32 size) {
    if (!sfx->mix || sfx->size == 0 || sfx->data == nullptr || dst->mix_buf == nullptr) {
        return false;
    }

    f32* dest = dst->mix_buf;
    const f32 vol = (f32)dst->volume_int / 64.0f;
    const f32 add = 3546900.0f / (dst->pitch * (f32)sfx->period);

    for (i32 i = 0; i < size; i++) {
        if (sfx->pos >= ml_sfx_wrap_pos(sfx)) {
            if (sfx->loop_start >= 0) {
                sfx->pos = (u32)sfx->loop_start;
                sfx->looping = true;
            } else {
                dest[i] = 0.0f;
                continue;
            }
        }
        const f32 f_sample = sfx->data[sfx->pos];
        dest[i] = f_sample * vol;

        sfx->add_pos += add;
        while (sfx->add_pos >= 1.0f) {
            sfx->add_pos -= 1.0f;
            sfx->pos++;
            if (sfx->pos >= ml_sfx_wrap_pos(sfx) && sfx->loop_start >= 0) {
                sfx->pos = (u32)sfx->loop_start;
                sfx->looping = true;
            }
        }
    }
    return true;
}

bool ml_sfx_normal_mix(MlSfx* sfx, MlSfx* dst, i32 size) {
    if (!sfx->mix || sfx->size == 0 || sfx->data == nullptr || dst->mix_buf == nullptr) {
        return false;
    }

    f32* dest = dst->mix_buf;
    const f32 vol = (f32)dst->volume_int / 64.0f;
    const f32 add = 3546900.0f / (dst->pitch * (f32)sfx->period);

    for (i32 i = 0; i < size; i++) {
        if (sfx->pos >= ml_sfx_wrap_pos(sfx)) {
            if (sfx->loop_start >= 0) {
                sfx->pos = (u32)sfx->loop_start;
                sfx->looping = true;
            } else {
                continue;
            }
        }
        const f32 f_sample = sfx->data[sfx->pos];
        dest[i] += f_sample * vol;

        sfx->add_pos += add;
        while (sfx->add_pos >= 1.0f) {
            sfx->add_pos -= 1.0f;
            sfx->pos++;
            if (sfx->pos >= ml_sfx_wrap_pos(sfx) && sfx->loop_start >= 0) {
                sfx->pos = (u32)sfx->loop_start;
                sfx->looping = true;
            }
        }
    }
    return true;
}

void ml_sfx_surround(MlSfx* sfx, i32 len) {
    if (sfx->surround_buf == nullptr) {
        return;
    }

    i32 samples = len + sfx->surround_delay;
    assert(samples <= sfx->surround_buf_samples && "surround buffer too small for this tick");
    if (samples > sfx->surround_buf_samples) {
        samples = sfx->surround_buf_samples;
    }
    if (samples > 0) {
        memset(sfx->surround_buf, 0, sizeof(f32) * (size_t)samples);
    }
}

void ml_sfx_set_sample_rate(MlSfx* sfx, i32 rate) {
    if (rate <= 0) {
        return;
    }
    sfx->sample_rate = rate;
    sfx->surround_delay = (i32)((rate / 1000.0) * 5.0);

    if (sfx->echo != nullptr && sfx->owns_echo) {
        free(sfx->echo);
        sfx->echo_max_samples = rate * 2 * 5;
        sfx->echo = (f32*)calloc((size_t)sfx->echo_max_samples, sizeof(f32));
        sfx->owns_echo = (sfx->echo != nullptr);
        sfx->echo_pos = 0;
    }
}

void ml_sfx_set_tick_capacity(MlSfx* sfx, i32 max_tick_frames) {
    if (max_tick_frames <= 0) {
        return;
    }

    const i32 surround_samples = max_tick_frames + sfx->surround_delay;
    if (sfx->surround_buf != nullptr && sfx->owns_surround_buf && surround_samples > sfx->surround_buf_samples) {
        f32* new_buf = (f32*)calloc((size_t)surround_samples, sizeof(f32));
        if (new_buf != nullptr) {
            free(sfx->surround_buf);
            sfx->surround_buf = new_buf;
            sfx->surround_buf_samples = surround_samples;
        }
    }

    const i32 mix_samples = max_tick_frames * sfx->mix_buf_channels;
    if (sfx->mix_buf != nullptr && sfx->owns_mix_buf && mix_samples > sfx->mix_buf_samples) {
        f32* new_buf = (f32*)calloc((size_t)mix_samples, sizeof(f32));
        if (new_buf != nullptr) {
            free(sfx->mix_buf);
            sfx->mix_buf = new_buf;
            sfx->mix_buf_samples = mix_samples;
            sfx->size = (u32)mix_samples;
        }
    }
}
