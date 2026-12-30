#pragma once

#include "SointuSynth.h"

namespace sointu
{
    // Sequencer, the timing is the same as the go player of sointu (audio.go)
    class Player
    {
    public:
        static Player* Create(const uint8_t* data, size_t size); // null if it's not a valid song
        Player* CreateVisuals() const; // only able to skip, but it's almost free; the song is shared

        const Song& GetSong() const { return *m_song; }
        uint32_t GetNumFrames() const { return m_numFrames; } // until the end, 0 if it's unknown
        bool IsMissingSamples() const { return m_synth->IsMissingSamples(); }

        // the rendering stops where the song ends, so the next call returns 0 frame and the one after resumes from the beginning
        // the synth isn't reset, so the last notes are still heard
        uint32_t Render(Frame* frames, uint32_t numFrames);
        void Skip(uint32_t numFrames);
        void Seek(uint32_t numFrames); // from the beginning
        void Reset();

        uint32_t GetOrder() const { return m_row / m_song->rowsPerPattern; }
        uint32_t GetRow() const { return m_row % m_song->rowsPerPattern; }

    private:
        static constexpr uint32_t kNumSeekFrames = 8 * kSampleRate;
        static constexpr uint32_t kMaxScannedFrames = 3600 * kSampleRate;
        static constexpr uint32_t kMaxScannedRowFrames = 60 * kSampleRate; // the speed can be so slow that the row never ends

    private:
        Player(const std::shared_ptr<const Song>& song, std::unique_ptr<Synth>&& synth, uint32_t numFrames);

        static uint32_t FindNumFrames(const std::shared_ptr<const Song>& song);

        bool IsRowEnding() const { return m_rowTime >= m_numRowFrames; }
        bool IsEnding() const { return IsRowEnding() && m_nextRow == m_song->GetNumRows(); }
        void NextRow();
        void SkipRows(uint32_t numFrames); // only the sequencer, the envelopes and the oscillators
        void RenderAndDiscard(uint32_t numFrames);

    private:
        std::shared_ptr<const Song> m_song;
        std::unique_ptr<Synth> m_synth;
        const uint32_t m_numFrames;
        const int32_t m_numRowFrames;

        uint32_t m_row;
        uint32_t m_nextRow;
        int32_t m_rowTime;
        std::vector<uint32_t> m_voices; // last one triggered by each track
    };
}
// namespace sointu
