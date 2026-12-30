#include "SkaleEffect.h"
#include "SkaleEffectFreeverb2.h"
#include "SkaleEffectMdaDelay.h"
#include "SkaleEffectMdaImage.h"
#include "SkaleEffectMdaRoundpan.h"
#include "SkaleEffectMdaStereo.h"
#include "SkaleEffectMdaThruZero.h"
#include "SkaleEffectSChorus.h"
#include "SkaleEffectScMultiTapDelay.h"
#include "SkaleEffectSDelay.h"
#include "SkaleEffectSEcho.h"
#include "SkaleEffectSFlanger.h"

#include <algorithm>

namespace skale
{
    std::unique_ptr<Effect> Effect::Create(const Song::Effect& settings)
    {
        // the songs only have the path of the plugin
        auto name = settings.path.substr(settings.path.find_last_of("\\/") + 1);
        std::transform(name.begin(), name.end(), name.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; });

        if (name == "mda delay.dll")
            return std::make_unique<EffectMdaDelay>(settings);
        if (name == "mda image.dll")
            return std::make_unique<EffectMdaImage>(settings);
        if (name == "mda stereo.dll")
            return std::make_unique<EffectMdaStereo>(settings);
        if (name == "mda thruzero.dll")
            return std::make_unique<EffectMdaThruZero>(settings);
        if (name == "mda roundpan.dll")
            return std::make_unique<EffectMdaRoundpan>(settings);
        if (name == "sc multi tap delay.dll")
            return std::make_unique<EffectScMultiTapDelay>(settings);
        if (name == "freeverb2.dll")
            return std::make_unique<EffectFreeverb2>(settings);
        if (name == "schorus.dll")
            return std::make_unique<EffectSChorus>(settings);
        if (name == "sflanger.dll")
            return std::make_unique<EffectSFlanger>(settings);
        if (name == "sdelay.dll")
            return std::make_unique<EffectSDelay>(settings);
        if (name == "secho.dll")
            return std::make_unique<EffectSEcho>(settings);
        return nullptr;
    }

    void EffectInterleaved::Process(Frame* frames, uint32_t numFrames)
    {
        for (auto* end = frames + numFrames; frames != end; frames++)
        {
            frames->left = ProcessValue(frames->left);
            frames->right = ProcessValue(frames->right);
        }
    }
}
// namespace skale