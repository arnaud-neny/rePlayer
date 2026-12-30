#include "SointuPlayer.h"

#include <algorithm>
#include <pmmintrin.h>

namespace sointu
{
    namespace
    {
        // the denormals are really slow and there are a lot of them in the delay lines and the filters
        class DenormalsDisabler
        {
        public:
            DenormalsDisabler() : m_state(_mm_getcsr()) { _mm_setcsr(m_state | _MM_FLUSH_ZERO_ON | _MM_DENORMALS_ZERO_ON); }
            ~DenormalsDisabler() { _mm_setcsr(m_state); }

        private:
            const uint32_t m_state;
        };
    }
    // namespace

    Player* Player::Create(const uint8_t* data, size_t size)
    {
        std::shared_ptr<const Song> song = Song::Load(data, size);
        if (song == nullptr)
            return nullptr;
        auto synth = Synth::Create(*song, false);
        if (synth == nullptr)
            return nullptr;
        return new Player(song, std::move(synth), FindNumFrames(song));
    }

    Player* Player::CreateVisuals() const
    {
        return new Player(m_song, Synth::Create(*m_song, true), m_numFrames);
    }

    Player::Player(const std::shared_ptr<const Song>& song, std::unique_ptr<Synth>&& synth, uint32_t numFrames)
        : m_song(song)
        , m_synth(std::move(synth))
        , m_numFrames(numFrames)
        , m_numRowFrames(int32_t(song->GetNumRowFrames()))
    {
        Reset();
    }

    uint32_t Player::Render(Frame* frames, uint32_t numFrames)
    {
        const DenormalsDisabler denormalsDisabler;
        for (uint32_t i = 0; i < numFrames; i++)
        {
            if (IsEnding())
            {
                if (i == 0)
                    m_nextRow = 0;
                return i;
            }
            if (IsRowEnding())
                NextRow();
            m_rowTime += m_synth->Render(frames[i]);
        }
        return numFrames;
    }

    void Player::Skip(uint32_t numFrames)
    {
        if (m_synth->IsSpeedModulated())
            RenderAndDiscard(numFrames);
        else
            SkipRows(numFrames);
    }

    void Player::Seek(uint32_t numFrames)
    {
        Reset();
        // a voice restarts from scratch with each note, so the envelopes, the oscillators and the last seconds are enough to be really close to the normal playback
        if (numFrames > kNumSeekFrames && !m_synth->IsSpeedModulated())
        {
            SkipRows(numFrames - kNumSeekFrames);
            numFrames = kNumSeekFrames;
        }
        RenderAndDiscard(numFrames);
    }

    void Player::Reset()
    {
        m_synth->Reset();
        m_row = m_nextRow = 0;
        m_rowTime = m_numRowFrames;
        m_voices.clear();
        for (uint32_t i = 0; i < m_song->tracks.size(); i++)
            m_voices.push_back(m_song->GetFirstVoice(i));
    }

    uint32_t Player::FindNumFrames(const std::shared_ptr<const Song>& song)
    {
        Player player(song, Synth::Create(*song, true), 0);
        if (!player.m_synth->IsSpeedModulated())
        {
            const auto numFrames = uint64_t(song->GetNumRows()) * song->GetNumRowFrames();
            return numFrames <= UINT32_MAX ? uint32_t(numFrames) : 0;
        }

        uint32_t numFrames = 0;
        uint32_t rowFrame = 0;
        while (!player.IsEnding())
        {
            if (player.IsRowEnding())
                rowFrame = numFrames;
            player.Skip(1);
            numFrames++;
            if (numFrames == kMaxScannedFrames || numFrames - rowFrame == kMaxScannedRowFrames)
                return 0;
        }
        return numFrames;
    }

    void Player::SkipRows(uint32_t numFrames)
    {
        while (numFrames)
        {
            if (IsEnding())
                m_nextRow = 0;
            if (IsRowEnding())
                NextRow();
            const auto numSkippedFrames = std::min(numFrames, uint32_t(m_numRowFrames - m_rowTime));
            m_synth->Skip(numSkippedFrames);
            m_rowTime += int32_t(numSkippedFrames);
            numFrames -= numSkippedFrames;
        }
    }

    void Player::RenderAndDiscard(uint32_t numFrames)
    {
        Frame frames[256];
        while (numFrames)
            numFrames -= Render(frames, std::min(numFrames, uint32_t(std::size(frames))));
    }

    void Player::NextRow()
    {
        m_row = m_nextRow++;
        m_rowTime = 0;
        for (uint32_t i = 0; i < m_song->tracks.size(); i++)
        {
            auto& track = m_song->tracks[i];
            const auto note = track.GetNote(GetOrder(), GetRow());
            if (note == Track::kHold)
                continue;
            m_synth->Release(m_voices[i]);
            if (note != Track::kNoteOff)
            {
                const auto firstVoice = m_song->GetFirstVoice(i);
                if (++m_voices[i] >= firstVoice + track.numVoices)
                    m_voices[i] = firstVoice;
                m_synth->Trigger(m_voices[i], note);
            }
        }
    }
}
// namespace sointu
