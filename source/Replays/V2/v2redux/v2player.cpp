// v2redux Player implementation: API facade over the native loader
// (v2load) + forked engine (v2core) + sequencer (v2seq).

#include "v2redux.h"
#include "v2eras.h"
#include "v2eradb.h"
#include "v2load.h"
#include "v2sanitize.h"
#include "v2seq.h"

#include <string.h>
#include <stdlib.h>
#include <math.h>

namespace v2redux {

// ---------------------------------------------------------------------------
// FP environment self-check
// ---------------------------------------------------------------------------

// The v0 engine semantics depend on IEEE-correct subnormal arithmetic
// (gate-held DECAY envelopes decay multiplicatively into the subnormal range
// and keep modulating -- proven audible in the fr08 reconstruction). A host
// built/linked with fast-math style flags sets FTZ/DAZ and silently breaks
// that, so we detect it at runtime and fail loudly instead.
bool fpEnvironmentOk()
{
  // volatile defeats constant folding; the product is subnormal for binary32.
  volatile float a = 1.0e-30f;
  volatile float b = 1.0e-12f;
  volatile float sub = a * b;          // 1e-42, subnormal
  if (sub == 0.0f)
    return false;                      // FTZ: flushed on write
  volatile float back = sub * 1.0e12f; // DAZ: treated as zero on read
  return back != 0.0f;
}

// ---------------------------------------------------------------------------
// PlayerImpl
// ---------------------------------------------------------------------------

struct PlayerImpl {
  V2MPlayer seq;          // embeds the 3MB synth instance; heap via Player
  uint8_t *song = nullptr; // our copy of the (canonicalized) v2m data
  size_t songLen = 0;
  uint64_t seed = 0;
  Era era = Era::Auto();
  EraSource eraSource = EraSource::VersionDefault;
  const char *eraLabel = nullptr;
  ChannelScopeCallback scopeCb = nullptr;
  void *scopeUser = nullptr;
  bool opened = false;

  // SongEnd::AfterTail state. Positions are song frames at 44100 Hz.
  Player::SongEnd songEnd = Player::SongEnd::AtLoopPoint;
  uint32_t maxTailMs = 15000;
  bool armed = false;      // play() was called
  bool tailEnded = false;  // AfterTail: the song is over, render() is silent
  uint64_t posFrames = 0;  // song position (frames) at the start of the next render
  uint32_t quietFrames = 0; // consecutive frames below the -60 dBFS threshold

  ~PlayerImpl() { free(song); }
};

Player::Player() : impl_(new PlayerImpl), detectedVersion_(-1) {}
Player::~Player() { delete impl_; }

Result Player::open(const void *v2mData, size_t length, const Era &era)
{
  PlayerImpl *im = impl_;
  if (im->opened) { im->seq.Stop(); im->opened = false; }
  // a re-open never inherits the previous song's tail state
  im->armed = false; im->tailEnded = false; im->posFrames = 0; im->quietFrames = 0;
  free(im->song); im->song = nullptr; im->songLen = 0;
  detectedVersion_ = -1;

  if (!fpEnvironmentOk())
    return Result::FpEnvBroken;
  if (!v2mData || length < 16)
    return Result::BadFile;

  // A non-auto era forces a baseline (research override / named profile)
  // regardless of the detected format version; its base must lie in the
  // compiled range. (Auto is validated against the detected version below.)
  if (!era.isAuto() && !behaviorVersionValid(era.base))
    return Result::UnsupportedVersion;

  // native loading: fingerprint the format version and canonicalize to the
  // v6 layout (v2load); the detected version drives the engine's era gates.
  V2LoadResult lr = v2loadCanonicalize(v2mData, length);
  detectedVersion_ = lr.version; // reported even on UnsupportedVersion
  if (lr.result != Result::OK)
    return lr.result;

  // resolve Auto via sha256_nospeech exception table + version default; the
  // DB entry may carry a traced host FPU mode. A caller-supplied hostFpu
  // (!= DEFAULT) overrides it; otherwise the era's mode is kept. A non-auto
  // era is honored as given (base already validated above).
  if (era.isAuto()) {
    im->eraLabel = nullptr;
    im->era = detail::resolveAutoEra(detectedVersion_, v2mData, lr.nospeechSize,
                                     &im->eraLabel);
    im->eraSource = im->eraLabel ? EraSource::Table : EraSource::VersionDefault;
    if (era.hostFpu != HOSTFPU_DEFAULT)
      im->era = im->era.withHostFpu(era.hostFpu);
    if (era.ronanShape != RONAN_SHAPE_DEFAULT)
      im->era = im->era.withRonanShape(era.ronanShape);
    if (era.renderFpu != RENDERFPU_PC24_NEAREST)
      im->era = im->era.withRenderFpu(era.renderFpu);
  } else {
    im->era = era;
    im->eraSource = EraSource::Explicit;
    im->eraLabel = nullptr;
  }

  // the loader's canonical copy is ours; V2MPlayer keeps pointers into it
  // for the song's lifetime
  im->song = lr.data;
  im->songLen = lr.size;

  im->seq.Init(1000);
  im->seq.SetEra(im->era);
  im->seq.SetChanScopeCallback(im->scopeCb, im->scopeUser);
  if (!im->seq.Open(im->song, 44100)) {
    free(im->song); im->song = nullptr;
    return Result::BadFile;
  }
  im->opened = true;
  return Result::OK;
}

Result Player::open(const void *v2mData, size_t length, int forceBehaviorVersion)
{
  // back-compat: -1 => Auto (detected version); 0..6 => force that baseline.
  return open(v2mData, length,
              forceBehaviorVersion < 0 ? Era::Auto() : Era::v(forceBehaviorVersion));
}

int Player::fileVersion() const { return detectedVersion_; }
Era Player::era() const { return impl_->opened ? impl_->era : Era::Auto(); }
EraSource Player::eraSource() const
{ return impl_->opened ? impl_->eraSource : EraSource::VersionDefault; }
const char *Player::eraLabel() const { return impl_->opened ? impl_->eraLabel : nullptr; }

void Player::play(uint32_t fromMs)
{
  if (!impl_->opened) return;
  impl_->seq.Play(fromMs);
  impl_->armed = true;
  impl_->tailEnded = false;
  impl_->posFrames = (uint64_t)fromMs * 44100u / 1000u;
  impl_->quietFrames = 0;
}

bool Player::isPlaying() const
{
  if (!impl_->opened) return false;
  if (impl_->songEnd == SongEnd::AfterTail && impl_->armed)
    return !impl_->tailEnded;
  return const_cast<V2MPlayer &>(impl_->seq).IsPlaying();
}

void Player::setSongEnd(SongEnd mode, uint32_t maxTailMs)
{
  impl_->songEnd = mode;
  impl_->maxTailMs = maxTailMs;
}

void Player::render(float *stereoInterleaved, uint32_t frames)
{
  if (!impl_->opened) {
    memset(stereoInterleaved, 0, sizeof(float) * 2u * frames);
    if (impl_->scopeCb && frames) {
      const float *zeros[16] = {nullptr};
      impl_->scopeCb(impl_->scopeUser, zeros, frames);
    }
    return;
  }
  // V2MPlayer::Render outputs silence when stopped and the synth tail after
  // song end -- matching the API contract.
  PlayerImpl *im = impl_;
  if (im->songEnd != SongEnd::AfterTail || !im->armed) {
    im->seq.Render(stereoInterleaved, frames);
    detail::sanitizeSamples(stereoInterleaved, 2u * frames);
    im->posFrames += frames;
    return;
  }

  if (im->tailEnded) {
    memset(stereoInterleaved, 0, sizeof(float) * 2u * frames);
    if (im->scopeCb && frames) {
      const float *zeros[16] = {nullptr};
      im->scopeCb(im->scopeUser, zeros, frames);
    }
    im->posFrames += frames;
    return;
  }
  // AfterTail: render the chunk as usual (the sequencer keeps the synth
  // running past the loop point), then post-process frame by frame so that
  // output, fade and end decision do not depend on the chunk partition.
  im->seq.Render(stereoInterleaved, frames);
  // non-finite samples become 0 before the quiet detection looks at them
  detail::sanitizeSamples(stereoInterleaved, 2u * frames);
  const uint64_t loopFrames = im->seq.GetSongSamples();
  const uint64_t capFrames = (uint64_t)im->maxTailMs * 44100u / 1000u;
  const uint64_t fadeLen = capFrames < 88200u ? capFrames : 88200u; // 2000 ms
  const uint64_t fadeStart = capFrames - fadeLen;
  const uint32_t quietEnd = 22050; // 500 ms
  const float threshold = 0.001f;  // -60 dBFS

  uint32_t i = 0;
  if (im->posFrames < loopFrames) {
    uint64_t pre = loopFrames - im->posFrames;
    i = pre < frames ? (uint32_t)pre : frames;
  }
  for (; i < frames; i++) {
    float *f = stereoInterleaved + 2 * (size_t)i;
    if (im->tailEnded) { f[0] = 0.0f; f[1] = 0.0f; continue; }
    uint64_t t = im->posFrames + i - loopFrames; // frames since the loop point
    if (t >= capFrames) { // also covers maxTailMs == 0
      im->tailEnded = true; f[0] = 0.0f; f[1] = 0.0f; continue;
    }
    float l = f[0], r = f[1];
    float pk = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
    im->quietFrames = pk < threshold ? im->quietFrames + 1 : 0;
    // The fade is a pure function of t: it covers the last fadeLen frames
    // before the cap for every frame that is still playing (= the tail has not
    // yet been 500 ms continuously below -60 dBFS), however we got here
    // (seek into the window, mode or cap changed mid-tail).
    if (t >= fadeStart) {
      float g = (float)(capFrames - t) / (float)fadeLen;
      f[0] = l * g; f[1] = r * g;
    }
    if (im->quietFrames >= quietEnd || t + 1 >= capFrames)
      im->tailEnded = true; // this was the last frame of the song
  }
  // maxTailMs == 0: the song ends at the loop point, like AtLoopPoint
  if (capFrames == 0 && im->posFrames + frames >= loopFrames) im->tailEnded = true;
  im->posFrames += frames;
}

void Player::setSeed(uint64_t seed)
{
  impl_->seed = seed;
  impl_->seq.SetSeed(seed); // applied at the next play() (Reset re-inits)
}

void Player::setChannelMask(uint32_t mask)
{
  if (impl_->opened)
    impl_->seq.SetChanMask((sU32)mask);
}

int Player::getChannelPoly(int *dest16) const
{
  if (!impl_->opened) {
    for (int i = 0; i < 16; i++) dest16[i] = 0;
    return 0;
  }
  sInt tmp[17];
  const_cast<V2MPlayer &>(impl_->seq).GetPoly(tmp);
  for (int i = 0; i < 16; i++) dest16[i] = (int)tmp[i];
  return (int)tmp[16];
}

void Player::getChannelNoteOns(uint32_t *dest16) const
{
  if (!impl_->opened) {
    for (int i = 0; i < 16; i++) dest16[i] = 0;
    return;
  }
  const_cast<V2MPlayer &>(impl_->seq).GetNoteOns((sU32 *)dest16);
}

long long Player::lengthMs() const
{
  if (!impl_->opened) return 0;
  return (long long)impl_->seq.GetSongSamples() * 1000 / 44100;
}

void Player::getChannelLevels(float *dest16)
{
  if (!impl_->opened) {
    for (int i = 0; i < 16; i++) dest16[i] = 0.0f;
    return;
  }
  impl_->seq.GetChannelPeaks((sF32 *)dest16);
}

void Player::setChannelScopeCallback(ChannelScopeCallback cb, void *user)
{
  impl_->scopeCb = cb;
  impl_->scopeUser = user;
  if (impl_->opened)
    impl_->seq.SetChanScopeCallback(cb, user);
}

const uint8_t *Player::canonicalData(size_t *lengthOut) const
{
  if (!impl_->opened) {
    if (lengthOut) *lengthOut = 0;
    return nullptr;
  }
  if (lengthOut) *lengthOut = impl_->songLen;
  return impl_->song;
}

} // namespace v2redux
