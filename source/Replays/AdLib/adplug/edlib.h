/*
 * Adplug - Replayer for many OPL2/OPL3 audio file formats.
 * Copyright (C) 1999 - 2027 Simon Peter, <dn.tlp@gmx.net>, et al.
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
 * edlib.h - EdLib EDL (editor) and D01/S01 (with samples) players
 */

#ifndef H_ADPLUG_EDLIB
#define H_ADPLUG_EDLIB

#include <vector>

#include "d00.h"

// Common part: both formats are turned into a D00 image in memory, which is
// then played by the D00 player.
class CedlibPlayer: public Cd00Player
{
 protected:
  typedef std::vector<unsigned char> Image;

  CedlibPlayer(Copl *newopl)
    : Cd00Player(newopl)
    { };

  // Loads a D00 image (version 2 and above) into the D00 player.
  bool loadimage(const std::string &filename, const Image &image);

  // Stops the order list at 'track' where it would loop without ever reaching
  // an event, which would hang the player.
  static void fixtrack(Image &image, size_t track, size_t seqptr);

  static unsigned int word(const Image &image, size_t pos)
    {
      return pos + 1 < image.size() ? image[pos] | (image[pos + 1] << 8) : 0xffff;
    }
  static void setword(Image &image, size_t pos, unsigned int val)
    {
      if(pos + 1 < image.size()) {
        image[pos] = val & 0xff; image[pos + 1] = val >> 8;
      }
    }
  static void addword(Image &image, unsigned int val)
    {
      image.push_back(val & 0xff); image.push_back(val >> 8);
    }

  static bool readfile(Image &data, const std::string &filename,
                       const CFileProvider &fp, size_t maxsize);

  // Does this order list entry lead to at least one event?
  static bool hasevent(const Image &image, size_t seqptr, unsigned int seq);
};

// EDL: the work files of the editor
class CedlPlayer: public CedlibPlayer
{
 public:
  static CPlayer *factory(Copl *newopl);

  CedlPlayer(Copl *newopl)
    : CedlibPlayer(newopl)
    { };

  bool load(const std::string &filename, const CFileProvider &fp);

  std::string gettype();

 private:
  static bool unpack(const Image &in, Image &out);
  static bool convert(const Image &edl, Image &d00);
};

// D01: packed songs with a 10th voice that plays the samples in a S01 file
class Cd01Player: public CedlibPlayer
{
 public:
  static CPlayer *factory(Copl *newopl);

  Cd01Player(Copl *newopl)
    : CedlibPlayer(newopl)
    { };

  bool load(const std::string &filename, const CFileProvider &fp);
  bool update();
  void rewind(int subsong);

  std::string gettype();

  bool mixsamples(short *buf, unsigned long frames, unsigned long rate,
                  bool stereo, int volume);

 private:
  struct Sample {
    size_t pos, len;
    unsigned int rate;
  };

  Image song, pcm;
  std::vector<size_t> sampletracks;     // one per subsong
  std::vector<Sample> samples;

  bool vocheader(size_t pos, int &zero) const;
  void trimsample(Sample &s) const;

  struct {
    size_t track;                       // 0 = no track
    unsigned int ordpos, pattpos, del, speed, rhcnt, sample;
    // rePlayer begin: 2 is for looping, 1 is for stopped
    unsigned char seqend;
    bool oplend;                        // the nine other voices have ended
    // rePlayer end
  } voice;

  struct {
    const Sample *sample;               // 0 = silent
    double pos;
    double last, tail;                  // last level, and what fades out of it
    bool mixed;                         // mixsamples() called since last tick
  } output;

  void setsample(const Sample *sample);
  void updatevoice();
};

#endif
