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
 * edlib.cpp - EdLib EDL (editor) and D01/S01 (with samples) players
 *
 * NOTES:
 * The commands and tables are described in the documentation of EdLib 1.05a by
 * Jens-Christian Huus (JCH). The layout of the files themselves is not; it was
 * worked out from the songs, by comparing them with their D00 versions.
 *
 * EDL files are the memory of the editor (195840 bytes), packed with the PKWARE
 * Data Compression Library:
 *
 *   00000  track of voice 1: WORD FFFFh, WORD speed, then pairs of WORDs
 *          {transpose, sequence}, {FFFFh, restart position} or {FFFEh, unused}
 *   01c60  tracks of voices 2-9, 1c70h bytes each, the same after 10h bytes
 *   0ff00  170 sequences of 180h bytes: WORD number of rows, then pairs of
 *          WORDs {command (F000h = none), note}
 *   1fe00  D00 header, with the tables where its pointers say, except for:
 *   1fe79  9 WORDs: voice was on (1) or off (0) in the editor
 *   1fe8b  9 BYTEs: volume of the voices
 *
 * D01 files are D00 version 2 files with these differences:
 *
 *   - The block type is 80h, the version is 1 and the soundcard is 1.
 *   - There is a 10th voice for the samples: CXXX selects the sample, and a
 *     note plays it.
 *   - Offset 0075h points to the samples in the S01 file, 4 WORDs each:
 *     position, length, 0 and the Sound Blaster time constant.
 *   - The S01 file is made of whole VOC files, one after the other.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <binstr.h>

#include "debug.h"
#include "edlib.h"

#define D00_HEADER      0x77    // size of the D00 header
#define D00_MAXSIZE     0xffff  // pointers are 16 bit wide

static const unsigned char magic[6] = {'J', 'C', 'H', 0x26, 0x02, 0x66};

namespace {

// Provides a file that is already in memory
class CProvider_Memory: public CFileProvider
{
public:
  CProvider_Memory(const std::vector<unsigned char> &d)
    : data(d)
    { }

  binistream *open(std::string) const
    {
      return new binisstream(const_cast<unsigned char *>(&data[0]), data.size());
    }

  void close(binistream *f) const
    {
      delete f;
    }

private:
  const std::vector<unsigned char> &data;
};

}

/*** CedlibPlayer *****************************************/

bool CedlibPlayer::readfile(Image &data, const std::string &filename,
                            const CFileProvider &fp, size_t maxsize)
{
  binistream *f = fp.open(filename); if(!f) return false;
  const unsigned long size = fp.filesize(f);

  if(!size || size > maxsize) { fp.close(f); return false; }

  data.resize(size);
  f->seek(0);
  f->readString((char *)&data[0], size);
  fp.close(f);
  return true;
}

bool CedlibPlayer::loadimage(const std::string &filename, const Image &image)
{
  if(filedata) { delete [] filedata; filedata = 0; }
  return Cd00Player::load(filename, CProvider_Memory(image));
}

bool CedlibPlayer::hasevent(const Image &image, size_t seqptr, unsigned int seq)
{
  size_t pos = seqptr + 2 * seq;

  if(pos + 1 >= image.size()) return true;      // the voice stops here
  pos = word(image, pos);
  if(pos + 2 > image.size()) return true;       // same

  for(unsigned int event; (event = word(image, pos)) != 0xffff; pos += 2)
    if(event < 0x4000 || event >> 12 == 6) return true; // note or cut

  return false;
}

void CedlibPlayer::fixtrack(Image &image, size_t track, size_t seqptr)
{
  const size_t          orders = track + 2;     // speed comes first
  std::vector<int>      visited;                // number of events + 1
  size_t                pos = 0;
  int                   events = 0;

  // Follow the order list in the same way as the D00 player does
  while(orders + 2 * pos + 1 < image.size()) {
    unsigned int ord = word(image, orders + 2 * pos);

    if(ord == 0xfffe) return;
    if(ord == 0xffff) {
      const size_t jump = pos;

      if(orders + 2 * pos + 3 >= image.size()) return;
      pos = word(image, orders + 2 * pos + 2);
      if(jump >= visited.size()) visited.resize(jump + 1);
      if(visited[jump] == events + 1) {         // nothing since the last time
        setword(image, orders + 2 * jump, 0xfffe);
        return;
      }
      if(visited[jump]) return;                 // proper loop
      visited[jump] = events + 1;
      continue;
    }

    if(ord >= 0x9000) {
      ord = pos ? word(image, orders + 2 * (pos - 1)) : 0;
      pos++;
    } else if(ord >= 0x8000)
      ord = word(image, orders + 2 * ++pos);

    if(hasevent(image, seqptr, ord)) events++;
    pos++;
  }
}

/*** CedlPlayer *******************************************/

#define EDL_SIZE        195840  // size of the unpacked file
#define EDL_TRACKS      0x1c60  // tracks of voices 2-9
#define EDL_TRACKSIZE   0x1c70
#define EDL_TRACKHEAD   0x10
#define EDL_SEQ         0xff00
#define EDL_SEQSIZE     0x180
#define EDL_NUMSEQ      170
#define EDL_SEQROWS     95
#define EDL_HEADER      0x1fe00
#define EDL_VOLUME      (EDL_HEADER + 0x8b)
#define EDL_INST        (EDL_HEADER + 0x94)
#define EDL_NUMINST     0x400
#define EDL_SPFX        (EDL_HEADER + 0x8094)
#define EDL_NUMSPFX     0x800
#define EDL_LEVPULS     EDL_SPFX        // before version 4
#define EDL_NUMLEVPULS  0xff

CPlayer *CedlPlayer::factory(Copl *newopl)
{
  return new CedlPlayer(newopl);
}

bool CedlPlayer::load(const std::string &filename, const CFileProvider &fp)
{
  Image packed, edl, d00;

  if(!fp.extension(filename, ".edl")) return false;
  if(!readfile(packed, filename, fp, 2 * EDL_SIZE)) return false;
  if(!unpack(packed, edl) || !convert(edl, d00)) return false;

  AdPlug_LogWrite("CedlPlayer::load(\"%s\"): EDL file detected, %lu bytes as D00\n",
                  filename.c_str(), (unsigned long)d00.size());

  return loadimage(filename, d00);
}

std::string CedlPlayer::gettype()
{
  return std::string("EdLib (version ") + (char)('0' + version) + ")";
}

namespace {

// Decoder for files of the PKWARE Data Compression Library ("implode"). The
// format and its code lengths are those documented by blast.c of zlib, by Mark
// Adler.
class CExplode
{
public:
  CExplode(const std::vector<unsigned char> &d)
    : in(d), pos(2), bitbuf(0), bitcnt(0), eof(false)
    { }

  bool decode(std::vector<unsigned char> &out, size_t size);

private:
  struct Huffman {
    unsigned short count[14], symbol[256];

    Huffman(const unsigned char *rep, size_t n);        // run length encoded
  };

  const std::vector<unsigned char>      &in;
  size_t        pos;
  unsigned int  bitbuf, bitcnt;
  bool          eof;

  unsigned int bits(unsigned int n);
  unsigned int symbol(const Huffman &h);
};

CExplode::Huffman::Huffman(const unsigned char *rep, size_t n)
{
  unsigned char         length[256];
  unsigned short        offs[14];
  unsigned int          i, num = 0;

  for(; n; n--, rep++)
    for(i = 0; i <= (unsigned)(*rep >> 4) && num < 256; i++)
      length[num++] = *rep & 15;

  memset(count, 0, sizeof(count));
  memset(symbol, 0, sizeof(symbol));
  for(i = 0; i < num; i++) count[length[i]]++;
  offs[0] = offs[1] = 0;
  for(i = 1; i < 13; i++) offs[i + 1] = offs[i] + count[i];
  for(i = 0; i < num; i++) symbol[offs[length[i]]++] = i;
}

unsigned int CExplode::bits(unsigned int n)
{
  while(bitcnt < n) {
    if(pos >= in.size()) { eof = true; return 0; }
    bitbuf |= (unsigned int)in[pos++] << bitcnt;
    bitcnt += 8;
  }

  const unsigned int val = bitbuf & ((1U << n) - 1);
  bitbuf >>= n; bitcnt -= n;
  return val;
}

unsigned int CExplode::symbol(const Huffman &h)
{
  int code = 0, first = 0, index = 0;

  for(int len = 1; len < 14; len++) {
    code |= bits(1) ^ 1;                        // codes are stored inverted
    if(eof) return 0;
    if(code < first + h.count[len]) return h.symbol[index + code - first];
    index += h.count[len];
    first = (first + h.count[len]) << 1;
    code <<= 1;
  }

  eof = true;                                   // bad code
  return 0;
}

bool CExplode::decode(std::vector<unsigned char> &out, size_t size)
{
  static const unsigned char litlen[] = {
    11, 124, 8, 7, 28, 7, 188, 13, 76, 4, 10, 8, 12, 10, 12, 10, 8, 23, 8,
    9, 7, 6, 7, 8, 7, 6, 55, 8, 23, 24, 12, 11, 7, 9, 11, 12, 6, 7, 22, 5,
    7, 24, 6, 11, 9, 6, 7, 22, 7, 11, 38, 7, 9, 8, 25, 11, 8, 11, 9, 12,
    8, 12, 5, 38, 5, 38, 5, 11, 7, 5, 6, 21, 6, 10, 53, 8, 7, 24, 10, 27,
    44, 253, 253, 253, 252, 252, 252, 13, 12, 45, 12, 45, 12, 61, 12, 45,
    44, 173};
  static const unsigned char lenlen[] = {2, 35, 36, 53, 38, 23};
  static const unsigned char distlen[] = {2, 20, 53, 230, 247, 151, 248};
  static const unsigned short base[16] = {
    3, 2, 4, 5, 6, 7, 8, 9, 10, 12, 16, 24, 40, 72, 136, 264};
  static const unsigned char extra[16] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8};
  const Huffman litcode(litlen, sizeof(litlen)), lencode(lenlen, sizeof(lenlen)),
    distcode(distlen, sizeof(distlen));

  if(in.size() < 4 || in[0] > 1 || in[1] < 4 || in[1] > 6) return false;

  out.clear();
  out.reserve(size);

  for(;;) {
    if(bits(1)) {                               // copy from earlier output
      const unsigned int sym = symbol(lencode);
      unsigned int      len = base[sym] + bits(extra[sym]);
      if(eof) return false;
      if(len == 519) return out.size() == size; // end of file

      const unsigned int low = len == 2 ? 2 : in[1];
      size_t            dist = symbol(distcode) << low;
      dist += bits(low) + 1;
      if(eof || dist > out.size() || len > size - out.size()) return false;
      while(len--) out.push_back(out[out.size() - dist]);
    } else {
      const unsigned int c = in[0] ? symbol(litcode) : bits(8);
      if(eof || out.size() == size) return false;
      out.push_back(c);
    }
  }
}

}

bool CedlPlayer::unpack(const Image &in, Image &out)
{
  return CExplode(in).decode(out, EDL_SIZE) &&
    !memcmp(&out[EDL_HEADER], magic, sizeof(magic));
}

bool CedlPlayer::convert(const Image &edl, Image &d00)
{
  const unsigned char   *head = &edl[EDL_HEADER];
  unsigned int          ver = head[7];
  size_t                tracks[9], seqptr, i;
  unsigned int          numseq = 1, numinst = 1, numspfx = 0;
  int                   v;

  if(head[6] || ver > 4) return false;
  if(ver < 2) ver = 2;

  // The header. The pointers are set as soon as they are known.
  d00.assign(head, head + D00_HEADER);
  d00[7] = ver;
  if(!d00[8]) d00[8] = 70;                      // the default timer speed
  d00[9] = 1;                                   // one song per file
  d00[10] = 0;
  setword(d00, 0x75, 0xffff);

  // Tracks
  for(v = 0; v < 9; v++) {
    size_t pos = v ? EDL_TRACKS + (v - 1) * EDL_TRACKSIZE + EDL_TRACKHEAD : 0;
    const size_t end = v < 8 ? EDL_TRACKS + v * EDL_TRACKSIZE : EDL_SEQ;
    unsigned int row = 0;

    tracks[v] = d00.size();
    addword(d00, word(edl, pos + 2));           // speed

    for(;; row++) {
      pos += 4;
      const unsigned int cmd = pos < end ? word(edl, pos) : 0xfffe;
      const unsigned int seq = word(edl, pos + 2);

      if(cmd == 0xffff) {
        // The position counts WORDs, like in the D00 format
        if(seq < 2 * row) {
          addword(d00, cmd); addword(d00, seq);
        } else
          addword(d00, 0xfffe);                 // voice is empty
        break;
      }
      if(cmd == 0xfffe || seq >= EDL_NUMSEQ) {
        addword(d00, 0xfffe);
        break;
      }
      addword(d00, 0x8000 | (cmd & 0x1ff)); addword(d00, seq);
      if(seq >= numseq) numseq = seq + 1;
    }
  }

  // Sequences
  seqptr = d00.size();
  setword(d00, 0x6d, seqptr);
  d00.resize(seqptr + 2 * numseq);
  for(i = 0; i < numseq; i++) {
    const size_t        seq = EDL_SEQ + i * EDL_SEQSIZE + 2;
    unsigned int        rows = word(edl, seq - 2), row = 0;

    if(d00.size() > D00_MAXSIZE) return false;
    setword(d00, seqptr + 2 * i, d00.size());

    if(rows > EDL_SEQROWS) rows = EDL_SEQROWS;
    while(row < rows) {
      const unsigned int cmd = word(edl, seq + 4 * row);
      unsigned int note = word(edl, seq + 4 * row + 2), count = 0;

      if(cmd == 0xffff) break;                  // end of sequence
      row++;

      if(cmd >> 12 == 6)                        // cut: has no note
        note = 0;
      else if(cmd >= 0x7000 && cmd < 0xf000)
        addword(d00, cmd);

      if(cmd >> 12 == 0xb && ver == 4) {
        if((cmd & 0xfff) < EDL_NUMSPFX && (cmd & 0xfff) >= numspfx)
          numspfx = (cmd & 0xfff) + 1;
      } else if(cmd >> 12 == 0xc)
        if((cmd & 0xfff) < EDL_NUMINST && (cmd & 0xfff) >= numinst)
          numinst = (cmd & 0xfff) + 1;

      // Only real notes can be tied
      if(!(note & 0x7f) || (note & 0xff) == 0x7e)
        note &= 0xff;
      else
        note &= 0x20ff;

      // The rows that prolong this event are stored as a number: rests after
      // a rest or a cut, holds after anything else
      const unsigned int hold = (note & 0x7f) ? 0x7e : note;
      while(row < rows && count < 31 && word(edl, seq + 4 * row) == 0xf000 &&
            (word(edl, seq + 4 * row + 2) & 0xff) == hold) {
        count++; row++;
      }

      if(cmd >> 12 == 6)
        addword(d00, 0x6000 | count);
      else
        addword(d00, note | (count << 8));
    }
    addword(d00, 0xffff);
  }

  // SpFX table. Include all entries that are linked to.
  for(i = 0; i < numspfx; i++) {
    const size_t        pos = EDL_SPFX + 8 * i;
    const unsigned int  ins = word(edl, pos) & 0xfff, next = word(edl, pos + 6);

    if(ins < EDL_NUMINST && ins >= numinst) numinst = ins + 1;
    if(next < EDL_NUMSPFX && next >= numspfx) numspfx = next + 1;
  }

  // Instruments
  size_t inst = d00.size();
  setword(d00, 0x6f, inst);
  d00.insert(d00.end(), &edl[EDL_INST], &edl[EDL_INST] + 16 * numinst);
  if(ver < 4)
    // The instruments may point to unused entries of the LevelPuls table
    for(i = 0; i < numinst; i++) {
      const unsigned int lp = d00[inst + 16 * i + 11];
      static const unsigned char unused[4] = {0, 0, 0, 0};

      if(lp && (lp > EDL_NUMLEVPULS ||
                !memcmp(&edl[EDL_LEVPULS + 4 * (lp - 1)], unused, 4)))
        d00[inst + 16 * i + 11] = 0;
    }

  if(d00.size() > D00_MAXSIZE) return false;
  setword(d00, 0x73, d00.size());
  if(ver == 4)
    d00.insert(d00.end(), &edl[EDL_SPFX], &edl[EDL_SPFX] + 8 * numspfx);
  else
    d00.insert(d00.end(), &edl[EDL_LEVPULS], &edl[EDL_LEVPULS] + 4 * EDL_NUMLEVPULS);

  // Pointers to the tracks and volumes, 32 bytes
  if(d00.size() > D00_MAXSIZE) return false;
  setword(d00, 0x6b, d00.size());
  for(v = 0; v < 9; v++) addword(d00, tracks[v]);
  d00.insert(d00.end(), &edl[EDL_VOLUME], &edl[EDL_VOLUME] + 9);
  d00.insert(d00.end(), 5, 0);

  // Empty song message
  if(d00.size() > D00_MAXSIZE) return false;
  setword(d00, 0x71, d00.size());
  addword(d00, 0xffff);

  for(v = 0; v < 9; v++) fixtrack(d00, tracks[v], seqptr);
  return true;
}

/*** Cd01Player *******************************************/

#define D01_HEADER      0x79    // one more pointer than in D00
#define D01_TPOIN       32      // size of the pointers to the tracks of a song
#define D01_NUMSAMPLES  256     // more than enough
#define S01_MAXSIZE     0x20000 // positions and lengths are 16 bit wide
#define VOC_HEADER      32      // file header, and header of the sound block
#define FADE_TIME       0.002   // time constant of the end of a sample, in s

CPlayer *Cd01Player::factory(Copl *newopl)
{
  return new Cd01Player(newopl);
}

bool Cd01Player::vocheader(size_t pos, int &zero) const
// Finds the header of a VOC file. The volume of the S01 files was changed
// with the headers in them, zero is what became of their zeros.
{
  static const char     id[] = "Creative Voice File\x1a\x1a";

  if(pos + VOC_HEADER > pcm.size()) return false;
  zero = pcm[pos + 21];
  if(zero > 112) return false;                  // too quiet to be recognized

  for(size_t i = 0; i < sizeof(id) - 1; i++) {
    const int diff = pcm[pos + i] - (128 - (128 - id[i]) * (128 - zero) / 128);
    if(diff < -2 || diff > 2) return false;
  }
  return true;
}

void Cd01Player::trimsample(Sample &s) const
// The lengths of the samples are too long: the end of the VOC file and the
// header of the next one would be heard as a click
{
  const size_t  end = s.pos + s.len;
  int           zero;

  for(size_t i = s.pos + 1; i < end; i++)
    if(vocheader(i, zero)) {
      s.len = i - s.pos;
      if(s.len > 1 && abs(pcm[i - 1] - zero) <= 1) s.len--;     // terminator
      return;
    }

  if(end == pcm.size() && s.len > 1 && s.pos >= VOC_HEADER &&
     vocheader(s.pos - VOC_HEADER, zero) && abs(pcm[end - 1] - zero) <= 1)
    s.len--;
}

bool Cd01Player::load(const std::string &filename, const CFileProvider &fp)
{
  size_t        tpoin, seqptr, table, newtpoin;
  unsigned int  i, v;

  if(!fp.extension(filename, ".d01")) return false;
  if(!readfile(song, filename, fp, D00_MAXSIZE)) return false;
  if(song.size() < D01_HEADER || memcmp(&song[0], magic, sizeof(magic)) ||
     song[6] != 0x80 || song[7] != 1 || !song[9] || song[10] != 1 ||
     word(song, 0x77) != 0xffff)
    return false;

  // Samples are optional: the song plays without them
  const size_t dot = filename.length() - 3;
  std::string samplename = filename;
  samplename[dot] = filename[dot] == 'D' ? 'S' : 's';
  if(!readfile(pcm, samplename, fp, S01_MAXSIZE) || pcm.size() < 7 ||
     memcmp(&pcm[0], magic, sizeof(magic)) || pcm[6] != 1)
    pcm.clear();

  AdPlug_LogWrite("Cd01Player::load(\"%s\"): D01 file detected, %lu bytes of samples\n",
                  filename.c_str(), (unsigned long)pcm.size());

  // There is no count of samples: take those that are in the file
  samples.clear();
  table = word(song, 0x75);
  for(i = 0; i < D01_NUMSAMPLES && table + 8 <= song.size(); i++, table += 8) {
    Sample s;
    s.pos = word(song, table); s.len = word(song, table + 2);
    if(word(song, table + 4) || word(song, table + 6) > 0xff ||
       s.pos >= pcm.size())
      break;
    if(s.len > pcm.size() - s.pos) s.len = pcm.size() - s.pos;
    s.rate = 1000000 / (256 - word(song, table + 6));
    trimsample(s);
    samples.push_back(s);
  }

  // Make it a D00 file by giving it pointers to nine instead of ten tracks
  tpoin = word(song, 0x6b); seqptr = word(song, 0x6d);
  newtpoin = song.size();
  if(newtpoin + D01_TPOIN * song[9] > D00_MAXSIZE) return false;
  setword(song, 0x6b, newtpoin);
  song[6] = 0; song[7] = 2; song[10] = 0;
  if(!song[8]) song[8] = 70;                    // the default timer speed

  sampletracks.clear();
  for(i = 0; i < song[9]; i++) {
    unsigned short ptr[10];
    unsigned char vol[9];
    const size_t pos = tpoin + D01_TPOIN * i;

    for(v = 0; v < 10; v++)
      ptr[v] = pos + D01_TPOIN <= newtpoin ? word(song, pos + 2 * v) : 0;
    for(v = 0; v < 9; v++)
      vol[v] = pos + D01_TPOIN <= newtpoin ? song[pos + 20 + v] : 0;

    for(v = 0; v < 9; v++) addword(song, ptr[v]);
    song.insert(song.end(), vol, vol + 9);
    song.insert(song.end(), 5, 0);
    sampletracks.push_back(ptr[9]);
  }
  for(i = 0; i < song[9]; i++) {
    for(v = 0; v < 9; v++)
      if(const size_t track = word(song, newtpoin + D01_TPOIN * i + 2 * v))
        fixtrack(song, track, seqptr);
    if(sampletracks[i]) fixtrack(song, sampletracks[i], seqptr);
  }

  return loadimage(filename, song);
}

std::string Cd01Player::gettype()
{
  return std::string(samples.empty() ? "EdLib packed (version 1, samples missing)"
                     : "EdLib packed (version 1, with samples)");
}

void Cd01Player::rewind(int subsong)
{
  Cd00Player::rewind(subsong);

  memset(&voice, 0, sizeof(voice));
  memset(&output, 0, sizeof(output));
  voice.track = cursubsong < sampletracks.size() ? sampletracks[cursubsong] : 0;
  voice.seqend = !voice.track;
  if(voice.track) voice.speed = word(song, voice.track);
  if(voice.track + 4 > song.size() || !voice.speed) {
    voice.track = 0; voice.seqend = true;
  }
}

bool Cd01Player::update()
{
  // Keep the samples in sync when nothing was mixed, as when seeking
  if(!output.mixed) {
    if(output.sample) output.pos += output.sample->rate / getrefresh();
    output.last = output.tail = 0;
  }
  output.mixed = false;

  const bool playing = Cd00Player::update();

  updatevoice();

  // rePlayer begin: wait for the ten voices, and restart the detection as we want to get notified only once per loop
  if(!playing) voice.oplend = true;
  if(!voice.oplend || !voice.seqend) return true;

  voice.oplend = false;
  if(voice.seqend == 2) voice.seqend = 0;
  return false;
  // rePlayer end
}

void Cd01Player::setsample(const Sample *sample)
// Samples are mostly cut by the next one: fade out to avoid clicks
{
  output.sample = sample;
  output.pos = 0;
  output.tail = output.last;
}

void Cd01Player::updatevoice()
// The same as a voice of a version 2 song in Cd00Player::update()
{
  const size_t  seqptr = word(song, 0x6d), orders = voice.track + 2;
  size_t        patt = 0;

  if(!voice.track) return;
  if(voice.del) { voice.del--; return; }
  voice.del = voice.speed;
  if(voice.rhcnt) { voice.rhcnt--; return; }

  for(;;) {
    // Process arrangement. The sequence of this entry is found again on every
    // event, as ordpos is only moved at its end.
    unsigned int ord = word(song, orders + 2 * voice.ordpos);

    if(ord == 0xfffe || orders + 2 * voice.ordpos + 1 >= song.size()) {
      voice.seqend = true;
      return;
    }
    if(ord == 0xffff) {
      voice.seqend = true;
      if(orders + 2 * voice.ordpos + 3 >= song.size()) return;
      // rePlayer begin: 2 is for looping, 1 is for stopped
      voice.seqend = 2;
      // rePlayer end
      voice.ordpos = word(song, orders + 2 * voice.ordpos + 2);
      continue;
    }
    if(ord >= 0x9000) {                         // set speed
      voice.speed = ord & 0xff;
      ord = voice.ordpos ? word(song, orders + 2 * (voice.ordpos - 1)) : 0;
      voice.ordpos++;
      if(!voice.speed) { voice.track = 0; voice.seqend = true; return; }
    } else if(ord >= 0x8000)                    // transpose: not for samples
      ord = word(song, orders + 2 * ++voice.ordpos);

    patt = seqptr + 2 * ord;
    if(patt + 1 >= song.size() || word(song, patt) + 2U > song.size()) {
      voice.seqend = true;
      return;
    }
    patt = word(song, patt);

    // Process sequence
    for(;;) {
      const unsigned int event = word(song, patt + 2 * voice.pattpos);

      if(event == 0xffff) break;
      voice.pattpos++;

      if(event < 0x4000) {                      // note
        const unsigned int note = event & 0xff;

        voice.rhcnt = (event >> 8) & 0x1f;
        // Rests don't stop a sample. All notes play it at its own rate: songs
        // use whatever note, even for the same drum.
        if((note & 0x7f) && note != 0x7e)
          setsample(voice.sample < samples.size() ? &samples[voice.sample] : 0);
        return;
      }
      if(event >> 12 == 6) {                    // cut
        voice.rhcnt = event & 0xfff;
        setsample(0);
        return;
      }
      if(event >> 12 == 0xc)                    // set sample
        voice.sample = event & 0xfff;
    }

    voice.pattpos = 0;
    voice.ordpos++;
  }
}

bool Cd01Player::mixsamples(short *buf, unsigned long frames, unsigned long rate,
                            bool stereo, int volume)
{
  output.mixed = true;
  if((!output.sample && !output.tail) || !rate) return false;

  const double fade = exp(-1 / (FADE_TIME * rate));
  for(; frames; frames--) {
    double level = 0;

    if(output.sample && output.pos >= output.sample->len) setsample(0);
    if(output.sample) {
      // 8 bit unsigned, with linear interpolation
      const Sample &s = *output.sample;
      const size_t pos = (size_t)output.pos;
      const int cur = pcm[s.pos + pos] - 128;
      const int next = pos + 1 < s.len ? pcm[s.pos + pos + 1] - 128 : cur;

      level = cur + (next - cur) * (output.pos - pos);
      output.pos += (double)s.rate / rate;
    } else if(!output.tail) {
      output.last = 0;
      break;
    }

    output.tail *= fade;
    if(fabs(output.tail) < 0.01) output.tail = 0;
    output.last = level + output.tail;
    const int val = (int)(output.last * volume);

    for(int c = stereo ? 2 : 1; c; c--, buf++) {
      const int mixed = *buf + val;
      *buf = mixed > 32767 ? 32767 : mixed < -32768 ? -32768 : mixed;
    }
  }

  return true;
}
