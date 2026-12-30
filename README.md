# rePlayer (another multi-formats music player)

| [Getting started](#get-started) - [The deck](#the-deck) - [The library](#the-library) - [The song editor](#the-song-editor) - [The playlist](#the-playlist) - [The settings](#the-settings) - [The tray icon](#the-tray-icon) - [The patterns](#the-patterns) - [The properties](#the-properties) |
| :-------------------------------------------------------: |
| [Web sites](#web-sites) - [Third Parties](#third-parties) |

With this piece of software, you can play a lot of oldschool music format from the old times, such as the <b>Amiga</b> (which was the original purpose of this player), Atari, C64, Nintendo, Sega...  
But why doing that when you already have other softwares like xmplay, foobar, vlc... ? Well, nowadays, you download your music package from websites like Amiga Music Preservation, The Mod Archive, Modland... and drop your files in the software.  
As a maniac collector, it started to get very annoyed to keep up to date with newer songs from an artist, check for songs duplicates, and also some missing playback functionalities.  
So I started to write my own player, first to play default modules from the amiga using ImGui (for the interface), OpenMPT (to play amiga modules) and libcurl (to handle the downloads from the websites).  
I've improved it in my spare time, adding more playable formats, a way to handle my database(s), some features I've always wanted in other software...

So now, it's time for me to release it as I think some people can have interest in it.  
Oh, and occasionally, you can use it as a normal player as it can also play mowadays formats (mp3, wav, ogg...).

## Getting started

The first time, download the [lastest release](https://github.com/arnaud-neny/rePlayer/releases/latest/download/rePlayer.zip), unzip it and start rePlayer.exe  
The software will try to auto-update itself each time you start it, so you won't have to download it again.  
If you want to play your own files, just drag and drop them into the playlist. Or if you want to download new ones in the library, just click on import and select what you want it from (songs, artist or files), then search and pick your songs, you can later drag and drop from the library to the playlist.
The player works only on PC with Windows 10 (x64) and later versions, and Windows 7 and 8 (x86) available [here](https://github.com/arnaud-neny/rePlayer/releases/latest/download/rePlayer-win32.zip) (but doesn't support transparency, and it can be slow on this system because of the multi-threaded architecture of this player).

## The deck

![rePlayer's Deck](doc/deck.png)

The main panel where you can see your playing song, and interact with the playback:
1. VU meter (just a fancy visualizer).
2. Next to it is the vertical volume bar (drag and drop the slider, or use the mouse wheel or the media keys).
3. Song title.
4. Artist(s).
5. Playback informations (number of channels, playback type, player).
6. Seek bar displaying playback time and song length (and playlist position and size). It's possible you can't interact with it if the player doesn't allow it.
7. Classic playback buttons (go to previous song in the playlist, stop, play/pause, go to next song in the playlist, toggle the playlist or endless song loop).
8. Menu (access to settings, enable/disable other panels, close the application...).
9. Song metadata, click to expand/fold the deck (protracker instruments, id tags, extra informations...).

## The library

This where you manage all your songs and artists you've imported (or going to import), so you have there two tabs, one for songs and the other for the artists.
With the third tab, you can browse the online repositories where the song are imported from.

- ### The song tab (main library view)

![rePlayer's Library Songs](doc/libsongs.png)

1. Title bar, displaying the number of filtered songs (and selected) and some extra informations of our current state of the database.
2. Import button: click it to import files from you disk drives or artists or songs from online websites/databases.
3. Song tab button: the current tab button for the songs
4. Artists tab button (see next paragraph).
5. Browser button.
6. Combo to select the behavior of the search filter (7).
7. Search filter: type text their and it will filter your songs list.
8. Filter buttons: you can add (remove or move) more filter bars to help you refine you research with different criteria.
9. Song list.
10. Rating button: the rating you set to your song, from ----- (not available aka not set) and 0 to 10 half-stars plus a favorite <3.
11. End of playback button: to define the type end you want in your song. U means undefined (the player will detect it when it will reach the end of the song); F to fade out at the end, L to loop the song once.

Double click on a song will try to play it. If you already have a song playing from the playlist, you are not going to loose its tracking: this song is "shelved" and will resume at the end of the other song or if you go to the next one.  
Middle click on a song will open the song editor with this song as editable  
Right click on selected songs bring a menu:

    - Invert selection
    - Add to playlist
    - Add to artist (shortcut to assign the song to another artist)
    - Tags: you can assign the tags to the songs
    - Discard: remove the song from the database
    - Export as WAV
    - Merge songs: open a pop up where you can "merge" the songs (to remove duplicates but keep references between each other from different sources).
      In this editor, songs are by default merged if there are identical.
      Then you can do some drag and drop to force some merge.
      Double-click on a song will cancel the merge, but Ctrl+Double click will play it.
      Press F2 to rename the latest selected song and/or selection (using starting matching text).
      Press F7/F8 to focus on previous/next set of merged songs

- ### The artist tab

![rePlayer's Library Artists](doc/libartists.png)

1. Search filter: type text their and it will filter your artists list.
2. Artist list.
3. Editable Artist informations.
4. Source list where the artist has been imported from; each time you click the import button, it will automatically fetch all songs from this sources (The main purpose of this player for me).
5. Merge With Another Artist button: when importing from a website, it will create an artist from there. So you can have the same artist duplicated in the database. This is the way to combine these artists.

- ### The browser tab

![rePlayer's Repositories Browser](doc/libbrowser.png)

1. Folder (as a path) selection.
2. Filter the content of the current folder.
3. All items available in the current folder (more folders or/and songs). Double click to enter the folder or play the song. Right click to bring a popup menu to import to the library or add to playlist as casual entries.

## The song editor

![rePlayer's Song Editor](doc/songed.png)

You can edit all the properties of a song there.
- Info: database id (with L for library and P for playlist), file size, date when the file was added to the database and release year.
- Title: main song title.
- Subsong: if there are subsongs you can unfold by click the Subsong label. Change here the subsong title, end of playback behavior and rating.
- Artist: the artist(s); you can add, remove and re-order these.
- Tags: select/unselect your song tags here.
- Player: the current player used for the song and its extension. Sometimes, you can use different player for a song, select the one you want (click scan to put all usable on top of the combo). You can also change the extension here as sometimes, the player can identify the right format only with it.
- Settings: you can override here all the player parameters just for this song.
- Source: list of sources where the song comes from. You can discard a source there.

For some players, you can edit the song loop. For that you can simply enter the loop start and length (click on the numbers or drag and drop like a slider), or use the wave editor (E) where a wave form of the song is generated. There you can edit the loop range with left click; you can play the generated waveform and move its cursor with the right click. Silence is detected while the waveform is generated, or you can use the loop detector (it's working in most of the cases, but you might need to tweak it for some).

## The playlist

![rePlayer's Playlist](doc/playlist.png)

Add songs from the library here (from the library context menu, or drag and drop a selection from the library there).  
Or add songs from you disk drive (drag and drop).  
You can select the songs and reorder these. Click on the numbered button to track the song in its database (library/playlist); combined with Shift to track the artists too.  
An Url button to add a list of links to the playlist.  
Buttons to load, save or clear the playlist.  
And a button to sort (by type, artists, duration, type or random/shuffle). If you press Ctrl, the sort will happen only for entries after the current playing one.  
A checkbox to enable or disable the crossfade between songs.
Right click on the selection to bring some options such as Sort, Export as WAV, rescan ReplayGain.
Note 1: if you drag and drop files in there, the playlist will have a sidebar with buttons which open a database like the library managing all these files and urls. It's almost working the same way as the library.  
Note 2: while drag and dropping files, keep Ctrl pressed to force all files in the playlist (by default, they are filtered by their extension or prefix). Keep Shift pressed and the current playlist is cleared. You can also drop on the deck.  
Note 3: you can drag and drop url. On load, it will download the song or stream the online radio.

## The settings

![rePlayer's Settings](doc/settings.png)

Enable/disable the songs focus there (when a song start to play, it is focused in the playlist and/or database).  
Enable/disable the auto merge when a song is download from the library.  
AutoSave frequency of the rePlayer. (it will save on quit anyway).  
Enable/disable the media hot keys (for playback and volume).  
Change the curve for the volume.  
Enable the ReplayGain and/or the check for it on every load.  
Crossfade duration.  
Transparency of the windows (not available on the win32 release).  
Scale the UI if it's too small for you eyes.  
Live log can be enabled/disabled as well as its save on the disk. The logs retention can be changed too (older log files than the retention days limit are deleted).  
Extension can be associated with a replay or let the scanner choose the first available one.  
You can change the global settings of each players. I will not enter into the details here, I'm too lazy (I've just enabled by default my simple surround filter because I like it).

## The tray icon

There is a tray icon where you can see the playing song as a bubble info.  
There is a context menu (right click), to edit the windows states:
- Visible: is rePlayer visible or running in the background.
- Always On Top: the windows are always on top.
- Passthrough: the mouse clicks pass through the window and will click behind it (usefull when transparent).
- Minimal: only the deck is opened.
- Invert States: invert the values of the always on top, passthough and minimal (I like to invert all these to have the transparent deck only in the top right corner I can't interact with).
- Exit: guess what.

Left click will turn on/off the Visible flag.  
Middle click will turn on/off the invert States flag.

## The patterns

Realtime display of the current played pattern.
Options are available to show or hide some parts of the patterns. (Usefull if you want to watch the [Wrecklamation](https://modland.com/pub/modules/Fasttracker%202/Hoffman/wrecklamation.xm) from Hoffman with only the colors enabled).

## The properties

Display the properties of the current playing song. Some properties are realtime (such as openMPT and its patterns row, colums, order...)
Some data can be copied to the clipboard (such as instrument names, comments, tags...).

## Web Sites

Here are the actual web sites you can import from (and thank you for all these repositories):
- [Amiga Music Preservation](https://amp.dascene.net): one of the best organized amiga music repository.
- [ASMA](https://asma.atari.org): Atari SAP Music Archive.
- [High Voltage SID Collection](https://hvsc.de): an exclusive Commodore 64 repository.
- [Modland](http://modland.com/pub/modules): a multi-formats repository organized by format.
- [SNDH](https://sndh.atari.org): Atari ST YM2149 archive.
- [The Mod Archive](https://modarchive.org): a huge module repository.
- [VGMRips](https://vgmrips.net): the biggest and most active site for retro Video Game Music rips.
- [ZX-Art](https://zxart.ee): Large collection of 8-bit ZX Spectrum software, games, demoscene, chiptune music and pixel art graphics, sorted by demoparties, authors and years.

You can chat about some of these on the [Demozoo](https://discord.io/demozoo) discord server in the modland channel.

Or add some comments (and likes) there:
- [pouet](https://www.pouet.net/prod.php?which=94326)
- [demozoo](https://demozoo.org/productions/323598)
- [twitter/x](https://twitter.com/ArnaudNeny)
- [mastodon](https://mastodon.gamedev.place/@arnaud)
- [bluesky](https://bsky.app/profile/replayer.bsky.social)

## Third Parties

### System 3rd parties:
- [Curl](https://curl.se): library for transferring data with URLs.
- [Dear ImGui](https://github.com/ocornut/imgui/tree/docking): the docking version of Dear ImGui.
- [dllloader](https://github.com/tapika/dllloader): a windows tool to be able to load multiple times the same dll as if it is a new one (very helpful to avoid refactoring old code with global variables everywhere).
- [FFTW](https://www.fftw.org): library for computing the discrete Fourier transform.
- [JSON](https://github.com/nlohmann/json): JSON for Modern C++.
- [libarchive](https://github.com/libarchive/libarchive): to read and write streaming archives (zip, rar...).
- [libebur128](https://github.com/jiixyj/libebur128): a library implementing the EBU R128 loudness standard.
- [libxml2](https://gitlab.gnome.org/GNOME/libxml2): XML toolkit.
- [stb_sprintf](https://github.com/nothings/stb_sprintf): single-header-file sprintf replacement.
- [TagLib](https://taglib.org): to read tag from music formats.

### Replays 3rd parties:
- [adplug](https://github.com/adplug/adplug): a free AdLib sound player library.
- [Art Of Noise](https://github.com/RetrovertApp/playback-art-of-noise): Soundtracker for amiga with synth samples.
- [ASAP](http://asap.sourceforge.net): Another Slight Atari Player.
- [AtariAudio](https://github.com/arnaud-carre/AtariAudio): Simple library to play any Atari SNDH music file.
- [Ayumi](https://github.com/true-grue/ayumi): Highly precise emulation of AY-3-8910 and YM2149 sound chips. webAyumi for amad & fxm backend.
- [Buzzic 2](https://www.pouet.net/prod.php?which=54407): Music synthesizing tool.
- [Direct Stream Digital](https://github.com/Sound-Linux-More/sacd): Plays Philips DSDIFF and Sony DSF files, heavily inspired by SACD Decoder from Robert Tari.
- [dr_libs](https://github.com/mackron/dr_libs): FLAC and MP3 audio decoders; WAV audio loader and writer.
- [eupmini](https://github.com/gzaffin/eupmini): Music driver EUPHONY (Extension ".EUP") format player.
- [FAAD2](https://github.com/knik0/faad2): Freeware Advanced Audio (AAC) Decoder.
- [Farbrausch ViruZ II](https://github.com/spheenik/v2redux): Synthetizer (v2m). Using V2 Redux library.
- [FluidSynth](https://www.fluidsynth.org): a real-time software synthesizer based on the SoundFont 2 specifications.
- [FMPlayer](https://github.com/myon98/98fmplayer): PC-98 FM driver emulation.
- [Furnace](https://github.com/tildearrow/furnace): a multi-system chiptune tracker compatible with DefleMask modules.
- [game-music-emu](https://github.com/libgme/game-music-emu): collection of audio emulators for assorted video game console hardware (NES, Megadrive, Gameboy...).
- [GameBoy Tracker](https://vgmpf.com/Wiki/index.php?title=Game_Boy_Tracker): GameBoy Tracker, originally titled Paragon 5 GameBoy Tracker, is a tracker made for creating music and sound effects for the Game Boy and Game Boy Color. Reversed engineered using Claude.
- [gbsplay](https://github.com/mmitch/gbsplay): Gameboy sound player.
- [GoatTracker](https://sourceforge.net/p/goattracker2): A crossplatform music editor for creating Commodore 64 music.
- [Highly Advanced](https://bitbucket.org/losnoco/cog): Gameboy Advanced player.
- [Highly Competitive/snsf9x](https://github.com/loveemu/snsf9x): Super Nintendo music player.
- [Highly Experimental](https://bitbucket.org/losnoco/highly_experimental): Playstation and Playstation 2 music player.
- [Highly Quixotic](https://gitlab.com/kode54/highly_quixotic): QSound arcade audio sound chip and processor emulator library.
- [Highly Theoretical](https://bitbucket.org/losnoco/highly_theoretical): Saturn and Dreamcast music player.
- [HivelyTracker](https://github.com/pete-gordon/hivelytracker): ahx-thx-hvl formats.
- [iXalance](https://bitbucket.org/wothke/webixs): IXS player (Impulse Tracker modules with procedural samples).
- [JayTrax](https://proofofconcept.nl/portfolio/jaytrax): Jaytrax synth.
- [Ken](http://advsys.net/ken): in_ken plays all Ken Silverman's formats.
- [Klystrack](https://kometbomb.github.io/klystrack): klystrack is a tracker for making C64/NES/Amiga-style chiptunes on a modern platform.
- [LazyUSF](https://bitbucket.org/losnoco/lazyusf2): Nintendo 64 music player.
- [LIBKSS](https://github.com/digital-sound-antiques/libkss): LIBKSS is a music player library for MSX music formats, forked from MSXplug. Supported formats are .kss, .mgs, .bgm, .opx, .mpk, .mbm.
- [libtfmxaudiodecoder](https://github.com/mschwendt/libtfmxaudiodecoder): Library for TFMX & Future Composer audio decoding.
- [libvgm](https://github.com/ValleyBell/libvgm): to play vgm files (consoles).
- [mdxmini](https://github.com/mistydemeo/mdxmini): play back MDX chiptunes from the X68000 home computer.
- [MTPng](https://aminet.net/package/mus/play/mtpng_68k): MegaTracker Player (MTP or MTPng) is a program which will play most Apple IIgs SoundSmith and MegaTracker songs on your more modern computer.
- [MVX](https://github.com/ConspiracyHu/apEx-public): Conspiracy's MVX Synth. Reversed engineered using Claude.
- [NEZplug++](https://github.com/jprjr/libnezplug): using the [libnezplug](http://offgao.net/program/nezplug++.html) fork to decode .nsf, .nsfe, .hes, .kss, .gbr, .gbs, .ay, .sgc, .nsd, .mus.
- [Nuade](https://github.com/emoon/nuade): Nuade is a port of the player routines used in UADE from 68000 assembly to C.
- [OpenMPT](https://lib.openmpt.org/libopenmpt): all protracker like formats (ProTracker, Fast Tracker, Scream Tracker, Impulse Tracker...).
- [Opus](https://opus-codec.org): Opus Interactive Audio Codec.
- [Organya](https://www.cavestory.org/pixels-works/org-maker.php): music format used in Cave Story.
- [PMDWin](https://c60.la.coocan.jp): PC-98 PMD chiptunes.
- [PreTracker](https://github.com/RetrovertApp/playback-pretracker): A C replayer for PreTracker modules � the synth-driven tracker format by Pink / Abyss.
- [ProTrekkr](https://github.com/hitchhikr/protrekkr): Tracker/Synth program.
- [Psycle](https://sourceforge.net/projects/psycle): Psycle is a Music tracker (like FastTracker 2 or Impulse Tracker) combined with plugin modularity. It supports its own plugin API, the VST2 plugin standard, and a tracker style sampler playback.
- [PxTone](https://pxtone.org): PxTone Collage is a free but powerful music editor made by Pixel, the creator of Cave Story and Kero Blaster.
- [SBStudio](https://libpac.sourceforge.net): SBStudio is a tracker for MS-DOS written by Henning Hellstroem in the early 1990s.
- [sc68](https://sourceforge.net/projects/sc68): Atari ST and Amiga music player (sc68, sndh).
- [SidPlay](https://github.com/libsidplayfp/libsidplayfp): Commodore 64 formats (sid, mus).
- [SkaleTracker](https://www.pouet.net/prod.php?which=20929): Skale Tracker is a music tracker developed by Ruben Ramos Salvador (baktery) in the year 1998. Reversed engineered using Claude.
- [Sointu](https://github.com/vsariola/sointu): a modular software synthesizer and tracker for 4k intros, fork of 4klang. Ported to C++ using Claude.
- SoundMon: Sound Monitor (bp-bp3). I've rewritten some parts of the code as it didn't work as intented.
- [SunVox](https://warmplace.ru/soft/sunvox): SunVox is a small, fast and powerful modular synthesizer with pattern-based sequencer (tracker).
- [TIATracker](https://bitbucket.org/kylearan/tiatracker): a music tracker for making Atari VCS 2600 music on the PC, including a new sound routine for the VCS.
- [UADE](https://zakalwe.fi/uade): Unix Amiga Delitracker Emulator, customized a little bit for a better playback.
- [vgmstream](https://github.com/vgmstream/vgmstream): A library for playback of various streamed audio formats used in video games.
- [vio2sf](https://bitbucket.org/losnoco/vio2sf): Nintendo DS music player.
- [Vorbis](https://github.com/edubart/minivorbis): to decode OGG sound files.
- [WavPack](https://github.com/dbry/WavPack): Hybrid Lossless Wavefile Compressor.
- [WonderSwan](https://foobar2000.xrea.jp/?Input+64bit#f44897bc): aka foo_input_wsr. You can play the song data of BANDAI's Wonder Swan.
- [XMP](https://xmp.sourceforge.net): Libxmp is a library that renders module files to PCM data.
- [zingzong](https://github.com/benjihan/zingzong): A simple Microdeal quartet music file player.
- [ZXTune](https://zxtune.bitbucket.io): Crossplatform chiptunes player (without already owned libraries).