/*
 * Adplug - Replayer for many OPL2/OPL3 audio file formats.
 * Copyright (C) 1999 - 2007 Simon Peter, <dn.tlp@gmx.net>, et al.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * player.h - Replayer base class, by Simon Peter <dn.tlp@gmx.net>
 */

#ifndef H_ADPLUG_PLAYER
#define H_ADPLUG_PLAYER

#include <string>

#include "fprovide.h"
#include "opl.h"
#include "database.h"

#if defined(_MSC_VER) && _MSC_VER < 1900
#  define snprintf _snprintf
#endif

class CPlayer
{
public:
        CPlayer(Copl *newopl);
	virtual ~CPlayer();

/***** Operational methods *****/
	void seek(unsigned long ms);

	virtual bool load(const std::string &filename,	// loads file
			  const CFileProvider &fp = CProvider_Filesystem()) = 0;
	virtual bool update() = 0;			// executes replay code for 1 tick
	virtual void rewind(int subsong = -1) = 0;	// rewinds to specified subsong
	virtual float getrefresh() = 0;			// returns needed timer refresh rate

        // rePlayer begin: digital samples
        // Adds the digital samples of a song, which can't be played by an OPL,
        // to 16 bit PCM data. To be called after the OPL emulator has filled
        // buf, with the same number of frames. The volume is 256 for the full
        // scale; 128 is about as loud as a few voices of the OPL emulators.
        // Returns false if there's nothing to add, as is the case for nearly
        // all players.
        virtual bool mixsamples(short *buf, unsigned long frames,
                                unsigned long rate, bool stereo, int volume)
          { return false; }
        // rePlayer end

/***** Informational methods *****/
	unsigned long songlength(int subsong = -1);

	virtual std::string gettype() = 0;	// returns file type
	virtual std::string gettitle()		// returns song title
	  { return std::string(); }
	virtual std::string getauthor()		// returns song author name
	  { return std::string(); }
	virtual std::string getdesc()		// returns song description
	  { return std::string(); }
	virtual unsigned int getpatterns()	// returns number of patterns
	  { return 0; }
	virtual unsigned int getpattern()	// returns currently playing pattern
	  { return 0; }
	virtual unsigned int getorders()	// returns size of orderlist
	  { return 0; }
	virtual unsigned int getorder()		// returns currently playing song position
	  { return 0; }
	virtual unsigned int getrow()		// returns currently playing row
	  { return 0; }
	virtual unsigned int getspeed()		// returns current song speed
	  { return 0; }
	virtual unsigned int getsubsongs()	// returns number of subsongs
	  { return 1; }
	virtual unsigned int getsubsong()	// returns current subsong
	  { return 0; }
	virtual unsigned int getinstruments()	// returns number of instruments
	  { return 0; }
	virtual std::string getinstrument(unsigned int n)	// returns n-th instrument name
	  { return std::string(); }

    // rePlayer begin: patterns display
        struct PatternInfo
        {
                unsigned int    channels, rows; // size of the current pattern
                unsigned int    row;            // row being played
                unsigned int    effects;        // number of effects per cell (0 to 2)
                bool            volume;         // true when the cells have a volume
        };
        struct PatternCell
        {
                enum { None = -1, KeyOff = -2 };
                enum EffectType { Other, Pitch, Volume, Global };

                int             note = None;    // semitones from C-0
                int             instrument = None;
                int             volume = None;
                struct
                {
                        char            text[4] = {};   // empty when there is no effect
                        EffectType      type = Other;
                } effects[2];

                // types has one character per command: p(itch), v(olume), g(lobal) or anything else
                void seteffect(int n, const char *types, unsigned int command, char letter, unsigned int param);
                // 0-9 then A-Z
                static char getletter(unsigned int command)
                  { return char(command < 10 ? '0' + command : command < 36 ? 'A' + command - 10 : '?'); }
        };
        virtual bool getpatterninfo(PatternInfo &info)  // returns false when the player has no patterns
          { return false; }
        virtual void getpatterncell(unsigned int row, unsigned int channel, PatternCell &cell)
          {}
    // rePlayer end

    // rePlayer begin: save the factory player desc
    const class CPlayerDesc* player_desc = nullptr;
    // rePlayer end

protected:
	Copl		*opl;	// our OPL chip
	CAdPlugDatabase	*db;	// AdPlug Database

	static const unsigned short	note_table[12];	// standard adlib note table
	static const unsigned char	op_table[9];	// the 9 operators as expected by the OPL
};

#endif
