#pragma once

#include <stddef.h>
#include <stdint.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Sointu song (.yml/.json), see https://github.com/vsariola/sointu
namespace sointu
{
    static constexpr uint32_t kSampleRate = 44100;
    static constexpr uint32_t kMaxVoices = 32;

    struct Track
    {
        static constexpr uint8_t kNoteOff = 0;
        static constexpr uint8_t kHold = 1;

        uint32_t numVoices = 0; // each new note cycles through them
        bool isEffect = false; // the notes are values displayed in hexadecimal
        std::vector<int32_t> orders; // -1 if there is no pattern
        std::vector<std::vector<uint8_t>> patterns;

        uint8_t GetNote(uint32_t order, uint32_t row) const; // everything outside the patterns is a hold
    };

    struct Unit
    {
        std::string type; // empty for a comment
        std::string comment;
        int32_t id = 0; // target of the sends, 0 if there is none
        bool isDisabled = false;
        std::map<std::string, int32_t> params;
        std::vector<int32_t> varArgs; // delay times

        bool IsActive() const { return !type.empty() && !isDisabled; }
        int32_t GetParam(const char* name) const;
    };

    struct Instrument
    {
        std::string name;
        std::string comment;
        uint32_t numVoices = 0;
        bool isMuted = false; // only in the tracker, the compiled songs ignore it
        std::vector<Unit> units;
    };

    struct Song
    {
        uint32_t bpm = 0;
        uint32_t rowsPerBeat = 0;
        uint32_t rowsPerPattern = 0;
        uint32_t numOrders = 0;
        std::vector<Track> tracks;
        std::vector<Instrument> instruments;

        uint32_t GetNumRows() const { return numOrders * rowsPerPattern; }
        uint32_t GetNumRowFrames() const { return kSampleRate * 60 / (bpm * rowsPerBeat); }
        uint32_t GetNumVoices() const; // of the instruments
        uint32_t GetNumUnits() const;
        const Instrument* GetInstrument(uint32_t voice) const; // null if there is none
        uint32_t GetFirstVoice(uint32_t track) const;

        static bool IsValid(const uint8_t* data, size_t size); // only a quick check to reject the other files
        static std::unique_ptr<Song> Load(const uint8_t* data, size_t size);
    };
}
// namespace sointu
