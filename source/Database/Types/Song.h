#pragma once

#include "Artist.h"
#include "Proxy.h"
#include "Subsong.h"
#include "SubsongID.h"
#include "Tags.h"
#include <Helpers/CommandBuffer.h>
#include <Replays/ReplayTypes.h>

#include <Blob/BlobArray.h>
#include <Blob/BlobString.h>

namespace rePlayer
{
    template <Blob::Storage storage = Blob::kIsStatic>
    struct SongData : public Blob
    {
        typedef std::conditional<storage == Blob::kIsStatic, SubsongData<kIsStatic>[1], Array<SubsongData<kIsDynamic>>>::type Subsongs;

        SongID id = SongID::Invalid;                            // offset : 4
        uint32_t fileSize = 0;                                  // offset : 8
        uint32_t fileCrc = 0;                                   // offset : 12
        Tag tags;                                               // offset : 16
        uint16_t lastSubsongIndex = 0;                          // offset : 24
        uint16_t releaseYear = 0;                               // offset : 26
        BlobString<storage> name;                               // offset : 28
        BlobArray<ArtistID, storage> artistIds;                 // offset : 30
        BlobArray<SourceID, storage> sourceIds;                 // offset : 32
        BlobArray<CommandBuffer::Command, storage> metadata;    // offset : 34
        union
        {
            uint32_t dataType = 0;                              // offset : 36
            struct 
            {
                eExtension ext : 11;
                eReplay replay : 7;
                uint32_t databaseDay : 14;
            };
        };
        static_assert(uint16_t(eReplay::Count) <= 128 && uint16_t(eExtension::Count) <= 2048);
        Subsongs subsongs;                                      // offset : 40

        SongData();
    };

    template <>
    inline SongData<Blob::kIsStatic>::SongData()
    {}

    template <>
    inline SongData<Blob::kIsDynamic>::SongData()
        : subsongs(1)
    {}

    struct SongSheet : public SongData<Blob::kIsDynamic>
    {
        BlobSerializer Serialize() const;
        void Load(io::File& file);
        void Save(io::File& file) const;

        // refcount
        void AddRef();
        void Release();

        void Patch002104Replays(const CommandBuffer::Command* command, uint16_t numEntries, eReplay patchedReplay);
        void Patch002104UADE(const CommandBuffer::Command* command);
        void Patch002104VGM(const CommandBuffer::Command* command);

        const MediaType GetType() const { return { ext, replay }; }
        SongSheet& SetType(MediaType type) { ext = type.ext; replay = type.replay; return *this; }
    };

    class Song : public Proxy<Song, SongSheet>, protected SongData<Blob::kIsStatic>
    {
        friend struct Blob;
        friend struct Proxy<Song, SongSheet>;
        //friend struct SongSheet;
    public:
        Song() = default;

        // accessors
        const SongID GetId() const;
        const uint32_t GetFileSize() const;
        const uint32_t GetFileCrc() const;
        const Tag GetTags() const;
        const uint16_t GetReleaseYear() const;
        const uint16_t GetDatabaseDay() const;
        const MediaType GetType() const;
        const bool IsInvalid() const;
        const bool IsPackage() const;
        const bool IsUnavailable() const;
        const bool IsArchive() const;

        const char* GetName() const;

        const Span<ArtistID> ArtistIds() const;
        const uint16_t NumArtistIds() const;
        const ArtistID GetArtistId(uint32_t index) const;

        const Span<SourceID> SourceIds() const;
        const uint16_t NumSourceIds() const;
        const SourceID GetSourceId(uint32_t index) const;
        const char* const GetSourceName(uint32_t index = 0) const;

        const uint16_t GetLastSubsongIndex() const;
        const uint32_t GetSubsongDurationCs(uint32_t index) const;
        const ReplayGain GetSubsongReplayGain(uint32_t index) const;
        const uint8_t GetSubsongRating(uint32_t index) const;
        const SubsongState GetSubsongState(uint32_t index) const;
        const bool IsSubsongDiscarded(uint32_t index) const;
        const bool IsSubsongPlayed(uint32_t index) const;
        const char* GetSubsongName(uint32_t index) const;

        const Span<CommandBuffer::Command> Metadatas() const;

        // modifier
        void CopyTo(SongSheet* song) const;
        void CopySubsongsTo(SongSheet* song) const;

        static constexpr uint32_t kVersion = Version(0, 22, 23);
        void Patch(Database& db, uint32_t version);

    private:
        Song(Song&&) = delete;
        Song(const Song&) = delete;
        Song& operator=(const Song&) = delete;
        Song& operator=(Song&&) = delete;
    };
}
// namespace rePlayer