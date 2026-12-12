#include "Dsp.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace eq
{

namespace
{

const double kPi = 3.14159265358979323846;

// 受け付ける値の範囲。外れた値の行は捨てる。
const double kMinFrequencyHz = 10.0;
const double kMaxFrequencyHz = 22000.0;
const double kMaxGainDb = 24.0;
const double kMinQ = 0.1;
const double kMaxQ = 20.0;
const double kMaxVolume = 4.0;
const double kGainSmoothingSeconds = 0.010;
// 抑えた上げ幅が元へ戻る速さ。短いと低音の波形そのものを歪ませ、長いと上げ幅が戻るのが遅い。
const double kBoostReleaseSeconds = 0.250;

// ---- エフェクト ----
// 広がりがいちばん強いとき、左右の差を 3 倍（1 + この値）、左右の和を 0.7 倍（1 - この値）にする。
// 和も下げるのは、差を強めるだけだと出力が上限を超えやすく、音の大きい曲では広がりがほとんど打ち消されるため。
const double kWidthSideBoost = 2.0;
const double kWidthMidCut = 0.3;
// エフェクトを抑えたあと、元へ戻る速さ。上げ幅（250 ms）より短くする。長いと、音の大きい曲では
// 抑えたままになり、エフェクトがほとんどかからない（試算で、かかる割合が 2 割ほど）。
const double kEffectReleaseSeconds = 0.020;
// リバーブ。響きの長さは 1 秒あまり。遅れの長さ（ミリ秒）は、互いに割り切れない値を選ぶ（響きが濁らないように）。
const double kCombMs[kReverbCombs] = {25.31, 26.94, 28.96, 30.75, 32.24, 33.81, 35.31, 36.66};
const double kAllpassMs[kReverbAllpasses] = {12.61, 10.00, 7.73, 5.10};
const double kReverbSpreadMs = 0.52;   // 右は少し長くして、左右の響きを違える
const double kReverbFeedback = 0.84;   // 櫛形のフィルタが 1 周で残す割合
const double kReverbDampHz = 8000.0;   // 響きの高い音は、これより上から先に消える
const double kReverbAllpassGain = 0.5;
// 強さが 1 のとき、響きの大きさが元の音とほぼ同じになる倍率（白色雑音で測って決めた）。
const double kReverbWetGain = 0.05;
// 192 kHz まで、遅れの長さがそのまま入る大きさ。
const int kMaxCombLength = 8192;
const int kMaxAllpassLength = 4096;

double DbToLinear(double db)
{
    return pow(10.0, db / 20.0);
}

// [begin, end) を数値として読む。全部を読めて、有限の値なら true。
bool ParseNumber(const char* begin, const char* end, double* value)
{
    char buffer[64];
    while (begin < end && (*begin == ' ' || *begin == '\t'))
        ++begin;
    while (end > begin && (end[-1] == ' ' || end[-1] == '\t'))
        --end;
    size_t length = static_cast<size_t>(end - begin);
    if (length == 0 || length >= sizeof(buffer))
        return false;
    memcpy(buffer, begin, length);
    buffer[length] = '\0';

    char* stop = nullptr;
    double parsed = strtod(buffer, &stop);
    if (stop != buffer + length)
        return false;
    if (!(parsed == parsed) || parsed > 1e300 || parsed < -1e300) // NaN と無限大を弾く
        return false;
    *value = parsed;
    return true;
}

bool KeyIs(const char* begin, const char* end, const char* key)
{
    size_t length = strlen(key);
    return static_cast<size_t>(end - begin) == length && memcmp(begin, key, length) == 0;
}

void ParseLine(const char* begin, const char* end, Settings* settings)
{
    while (begin < end && (*begin == ' ' || *begin == '\t'))
        ++begin;
    if (begin == end || *begin == '#')
        return;

    const char* equals = begin;
    while (equals < end && *equals != '=')
        ++equals;
    if (equals == end)
        return;

    const char* keyEnd = equals;
    while (keyEnd > begin && (keyEnd[-1] == ' ' || keyEnd[-1] == '\t'))
        --keyEnd;
    const char* value = equals + 1;

    if (KeyIs(begin, keyEnd, "enabled"))
    {
        double number = 0.0;
        if (ParseNumber(value, end, &number))
            settings->enabled = (number != 0.0);
    }
    else if (KeyIs(begin, keyEnd, "preamp"))
    {
        double number = 0.0;
        if (ParseNumber(value, end, &number) && number >= -kMaxGainDb && number <= kMaxGainDb)
            settings->preampDb = number;
    }
    else if (KeyIs(begin, keyEnd, "volume"))
    {
        double number = 0.0;
        if (ParseNumber(value, end, &number) && number >= 0.0 && number <= kMaxVolume)
            settings->volume = number;
    }
    else if (KeyIs(begin, keyEnd, "limit"))
    {
        double number = 0.0;
        if (ParseNumber(value, end, &number))
            settings->limitBoost = (number != 0.0);
    }
    else if (KeyIs(begin, keyEnd, "width") || KeyIs(begin, keyEnd, "reverb"))
    {
        double number = 0.0;
        if (!ParseNumber(value, end, &number) || number < 0.0 || number > 1.0)
            return;
        if (KeyIs(begin, keyEnd, "width"))
            settings->width = number;
        else
            settings->reverb = number;
    }
    else if (KeyIs(begin, keyEnd, "band") || KeyIs(begin, keyEnd, "lowshelf") ||
             KeyIs(begin, keyEnd, "highshelf"))
    {
        BandType type = BandType::Peaking;
        if (KeyIs(begin, keyEnd, "lowshelf"))
            type = BandType::LowShelf;
        else if (KeyIs(begin, keyEnd, "highshelf"))
            type = BandType::HighShelf;

        const char* comma1 = value;
        while (comma1 < end && *comma1 != ',')
            ++comma1;
        if (comma1 == end)
            return;
        const char* comma2 = comma1 + 1;
        while (comma2 < end && *comma2 != ',')
            ++comma2;
        if (comma2 == end)
            return;

        BandSetting band = {};
        band.type = type;
        if (!ParseNumber(value, comma1, &band.frequencyHz) ||
            !ParseNumber(comma1 + 1, comma2, &band.gainDb) || !ParseNumber(comma2 + 1, end, &band.q))
            return;
        if (band.frequencyHz < kMinFrequencyHz || band.frequencyHz > kMaxFrequencyHz)
            return;
        if (band.gainDb < -kMaxGainDb || band.gainDb > kMaxGainDb)
            return;
        if (band.q < kMinQ || band.q > kMaxQ)
            return;
        if (settings->bandCount < kMaxBands)
            settings->bands[settings->bandCount++] = band;
    }
}

} // namespace

struct ReverbBuffers
{
    float comb[2][kReverbCombs][kMaxCombLength];
    float allpass[2][kReverbAllpasses][kMaxAllpassLength];
};

Settings BypassSettings()
{
    Settings settings = {};
    settings.enabled = false;
    settings.preampDb = 0.0;
    settings.volume = 1.0;
    settings.limitBoost = false;
    settings.width = 0.0;
    settings.reverb = 0.0;
    settings.bandCount = 0;
    return settings;
}

Settings ParseSettings(const char* text, size_t length)
{
    Settings settings = BypassSettings();
    if (text == nullptr)
        return settings;

    const char* end = text + length;
    // UTF-8 の BOM は読み飛ばす。
    if (length >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
        text += 3;

    const char* line = text;
    while (line < end)
    {
        const char* lineEnd = line;
        while (lineEnd < end && *lineEnd != '\n' && *lineEnd != '\r')
            ++lineEnd;
        ParseLine(line, lineEnd, &settings);
        line = lineEnd;
        while (line < end && (*line == '\n' || *line == '\r'))
            ++line;
    }
    return settings;
}

Biquad MakePeaking(double sampleRate, double frequencyHz, double gainDb, double q)
{
    const double a = pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * frequencyHz / sampleRate;
    const double cosW0 = cos(w0);
    const double alpha = sin(w0) / (2.0 * q);

    const double a0 = 1.0 + alpha / a;
    Biquad biquad;
    biquad.b0 = (1.0 + alpha * a) / a0;
    biquad.b1 = (-2.0 * cosW0) / a0;
    biquad.b2 = (1.0 - alpha * a) / a0;
    biquad.a1 = (-2.0 * cosW0) / a0;
    biquad.a2 = (1.0 - alpha / a) / a0;
    return biquad;
}

Biquad MakeLowShelf(double sampleRate, double frequencyHz, double gainDb, double q)
{
    const double a = pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * frequencyHz / sampleRate;
    const double cosW0 = cos(w0);
    const double alpha = sin(w0) / (2.0 * q);
    const double k = 2.0 * sqrt(a) * alpha;

    const double a0 = (a + 1.0) + (a - 1.0) * cosW0 + k;
    Biquad biquad;
    biquad.b0 = a * ((a + 1.0) - (a - 1.0) * cosW0 + k) / a0;
    biquad.b1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * cosW0) / a0;
    biquad.b2 = a * ((a + 1.0) - (a - 1.0) * cosW0 - k) / a0;
    biquad.a1 = -2.0 * ((a - 1.0) + (a + 1.0) * cosW0) / a0;
    biquad.a2 = ((a + 1.0) + (a - 1.0) * cosW0 - k) / a0;
    return biquad;
}

Biquad MakeHighShelf(double sampleRate, double frequencyHz, double gainDb, double q)
{
    const double a = pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * frequencyHz / sampleRate;
    const double cosW0 = cos(w0);
    const double alpha = sin(w0) / (2.0 * q);
    const double k = 2.0 * sqrt(a) * alpha;

    const double a0 = (a + 1.0) - (a - 1.0) * cosW0 + k;
    Biquad biquad;
    biquad.b0 = a * ((a + 1.0) + (a - 1.0) * cosW0 + k) / a0;
    biquad.b1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * cosW0) / a0;
    biquad.b2 = a * ((a + 1.0) + (a - 1.0) * cosW0 - k) / a0;
    biquad.a1 = 2.0 * ((a - 1.0) - (a + 1.0) * cosW0) / a0;
    biquad.a2 = ((a + 1.0) - (a - 1.0) * cosW0 - k) / a0;
    return biquad;
}

Processor::Processor()
    : bypassed_(true),
      channels_(0),
      bandCount_(0),
      targetGain_(1.0),
      currentGain_(1.0),
      gainStep_(1.0),
      boostAmount_(1.0),
      boostRelease_(1.0),
      targetWidth_(0.0),
      currentWidth_(0.0),
      targetReverb_(0.0),
      currentReverb_(0.0),
      effectAmount_(1.0),
      effectRelease_(1.0),
      reverb_(static_cast<ReverbBuffers*>(calloc(1, sizeof(ReverbBuffers)))),
      reverbDamp_(0.0)
{
    for (int side = 0; side < 2; ++side)
    {
        for (int i = 0; i < kReverbCombs; ++i)
        {
            combLength_[side][i] = 1;
            combIndex_[side][i] = 0;
            combFilter_[side][i] = 0.0f;
        }
        for (int i = 0; i < kReverbAllpasses; ++i)
        {
            allpassLength_[side][i] = 1;
            allpassIndex_[side][i] = 0;
        }
    }
    for (int i = 0; i < kMaxBands; ++i)
        limited_[i] = false;
    memset(coefficients_, 0, sizeof(coefficients_));
    memset(z1_, 0, sizeof(z1_));
    memset(z2_, 0, sizeof(z2_));
}

Processor::~Processor()
{
    free(reverb_);
}

// リバーブが覚えている音を消す（使っている長さの分だけ）。
void Processor::ClearReverb()
{
    if (reverb_ == nullptr)
        return;
    for (int side = 0; side < 2; ++side)
    {
        for (int i = 0; i < kReverbCombs; ++i)
        {
            memset(reverb_->comb[side][i], 0, sizeof(float) * static_cast<size_t>(combLength_[side][i]));
            combIndex_[side][i] = 0;
            combFilter_[side][i] = 0.0f;
        }
        for (int i = 0; i < kReverbAllpasses; ++i)
        {
            memset(reverb_->allpass[side][i], 0, sizeof(float) * static_cast<size_t>(allpassLength_[side][i]));
            allpassIndex_[side][i] = 0;
        }
    }
}

void Processor::Configure(const Settings& settings, double sampleRate, unsigned channels)
{
    // ナイキスト周波数より上のバンド、増減が 0 のバンドは使わない。
    Biquad coefficients[kMaxBands];
    bool limited[kMaxBands];
    int bandCount = 0;
    if (settings.enabled && sampleRate > 0.0)
    {
        for (int i = 0; i < settings.bandCount && i < kMaxBands; ++i)
        {
            const BandSetting& band = settings.bands[i];
            if (band.gainDb == 0.0 || band.frequencyHz >= sampleRate * 0.5)
                continue;
            limited[bandCount] = settings.limitBoost && band.gainDb > 0.0;
            switch (band.type)
            {
            case BandType::LowShelf:
                coefficients[bandCount++] = MakeLowShelf(sampleRate, band.frequencyHz, band.gainDb, band.q);
                break;
            case BandType::HighShelf:
                coefficients[bandCount++] = MakeHighShelf(sampleRate, band.frequencyHz, band.gainDb, band.q);
                break;
            default:
                coefficients[bandCount++] = MakePeaking(sampleRate, band.frequencyHz, band.gainDb, band.q);
                break;
            }
        }
    }

    const bool supported = channels >= 1 && channels <= static_cast<unsigned>(kMaxChannels);
    const double gain = DbToLinear(settings.preampDb) * settings.volume;
    // エフェクトは 2 チャンネルのときだけ。
    const bool effects = settings.enabled && channels == 2 && sampleRate > 0.0;
    const double width = effects ? settings.width : 0.0;
    const double reverb = (effects && reverb_ != nullptr) ? settings.reverb : 0.0;
    const bool anyEffect = width > 0.0 || reverb > 0.0;
    const bool bypassed = !settings.enabled || !supported || (bandCount == 0 && gain == 1.0 && !anyEffect);

    // 形が変わったときだけ状態を消す。同じ形なら引き継ぐ。
    if (bypassed || bandCount != bandCount_ || channels != channels_ || bypassed_)
    {
        memset(z1_, 0, sizeof(z1_));
        memset(z2_, 0, sizeof(z2_));
        boostAmount_ = 1.0;
    }
    boostRelease_ = (sampleRate > 0.0) ? 1.0 - exp(-1.0 / (kBoostReleaseSeconds * sampleRate)) : 1.0;

    // 音量は、素通しから入るときは新しい値から始め、それ以外は前の値からなめらかに動かす。
    // 素通しへ出るときは、次に入るときのために 1.0 に戻しておく。
    targetGain_ = bypassed ? 1.0 : gain;
    if (bypassed || bypassed_)
        currentGain_ = targetGain_;
    gainStep_ = (sampleRate > 0.0) ? 1.0 - exp(-1.0 / (kGainSmoothingSeconds * sampleRate)) : 1.0;

    // エフェクトの強さも、音量と同じように動かす。
    const bool fresh = bypassed || bypassed_ || channels != channels_;
    if (fresh)
    {
        currentWidth_ = width;
        effectAmount_ = 1.0;
    }
    targetWidth_ = width;
    effectRelease_ = (sampleRate > 0.0) ? 1.0 - exp(-1.0 / (kEffectReleaseSeconds * sampleRate)) : 1.0;

    // リバーブは、止まっていたところから始めるときに、遅れの長さを決めて、覚えている音を消す。
    const bool reverbWasRunning = !fresh && (targetReverb_ > 0.0 || currentReverb_ > 0.0);
    if (reverb > 0.0 && !reverbWasRunning)
    {
        for (int side = 0; side < 2; ++side)
        {
            const double spread = side * kReverbSpreadMs;
            for (int i = 0; i < kReverbCombs; ++i)
            {
                int length = static_cast<int>((kCombMs[i] + spread) * sampleRate / 1000.0);
                combLength_[side][i] = length < 1 ? 1 : (length > kMaxCombLength ? kMaxCombLength : length);
            }
            for (int i = 0; i < kReverbAllpasses; ++i)
            {
                int length = static_cast<int>((kAllpassMs[i] + spread) * sampleRate / 1000.0);
                allpassLength_[side][i] = length < 1 ? 1 : (length > kMaxAllpassLength ? kMaxAllpassLength : length);
            }
        }
        ClearReverb();
        reverbDamp_ = exp(-2.0 * kPi * kReverbDampHz / sampleRate);
        if (fresh)
            currentReverb_ = reverb;
    }
    else if (fresh)
    {
        currentReverb_ = reverb;
    }
    targetReverb_ = reverb;

    bypassed_ = bypassed;
    channels_ = channels;
    bandCount_ = bandCount;
    for (int i = 0; i < bandCount; ++i)
    {
        coefficients_[i] = coefficients[i];
        limited_[i] = limited[i];
    }
}

void Processor::Process(const float* input, float* output, unsigned frames)
{
    if (bypassed_)
    {
        if (input != output)
            memmove(output, input, static_cast<size_t>(frames) * channels_ * sizeof(float));
        return;
    }

    const unsigned channels = channels_;
    const int bandCount = bandCount_;
    const double targetGain = targetGain_;
    const double gainStep = gainStep_;
    double gain = currentGain_;

    const double boostRelease = boostRelease_;
    double samples[kMaxChannels];
    double added[kMaxChannels];
    double amount = boostAmount_;
    bool anyLimited = false;
    for (int band = 0; band < bandCount; ++band)
        anyLimited = anyLimited || limited_[band];

    // エフェクト。強さが全部 0 で、動いている途中でもなければ、通らない。
    const double targetWidth = targetWidth_;
    const double targetReverb = targetReverb_;
    double width = currentWidth_;
    double reverbLevel = currentReverb_;
    double effectAmount = effectAmount_;
    const bool reverbOn = reverb_ != nullptr && (targetReverb > 0.0 || reverbLevel > 0.0);
    const bool anyEffect = channels == 2 && (targetWidth > 0.0 || width > 0.0 || reverbOn);
    const double effectRelease = effectRelease_;
    const float damp = static_cast<float>(reverbDamp_);
    const float feedback = static_cast<float>(kReverbFeedback);
    const float allpassGain = static_cast<float>(kReverbAllpassGain);

    for (unsigned frame = 0; frame < frames; ++frame)
    {
        gain += (targetGain - gain) * gainStep;
        for (unsigned channel = 0; channel < channels; ++channel)
            samples[channel] = static_cast<double>(input[frame * channels + channel]) * gain;

        // 1. 抑えないバンド（下げているバンドなど）を、順番にかける。
        for (int band = 0; band < bandCount; ++band)
        {
            if (limited_[band])
                continue;
            const Biquad& c = coefficients_[band];
            for (unsigned channel = 0; channel < channels; ++channel)
            {
                const double in = samples[channel];
                const double out = c.b0 * in + z1_[band][channel];
                z1_[band][channel] = c.b1 * in - c.a1 * out + z2_[band][channel];
                z2_[band][channel] = c.b2 * in - c.a2 * out;
                samples[channel] = out;
            }
        }

        // 2. 上げ幅を抑えるバンドは、同じ入力に並べてかけ、足される分（フィルタの出力 - 入力）を合計する。
        //    順番にかけると、先のバンドが余裕を使い切って後のバンドが上がらなくなるため。
        if (anyLimited)
        {
            for (unsigned channel = 0; channel < channels; ++channel)
                added[channel] = 0.0;
            for (int band = 0; band < bandCount; ++band)
            {
                if (!limited_[band])
                    continue;
                const Biquad& c = coefficients_[band];
                for (unsigned channel = 0; channel < channels; ++channel)
                {
                    const double in = samples[channel];
                    const double out = c.b0 * in + z1_[band][channel];
                    z1_[band][channel] = c.b1 * in - c.a1 * out + z2_[band][channel];
                    z2_[band][channel] = c.b2 * in - c.a2 * out;
                    added[channel] += out - in;
                }
            }

            // 出力 = 入力 + 割合 x 足される分。どのチャンネルも上限を超えない、いちばん大きい割合を求める。
            // 左右の音の位置がずれないよう、全チャンネルで同じ割合を使う。
            double allowed = 1.0;
            for (unsigned channel = 0; channel < channels; ++channel)
            {
                const double size = fabs(added[channel]);
                const double room = kCeiling - fabs(samples[channel]);
                if (room <= 0.0)
                    allowed = 0.0; // 入力がもう上限にある。上げる余地が無い
                else if (size * allowed > room)
                    allowed = room / size;
            }

            // 下げるのはすぐ、戻すのはゆっくり。
            amount += (1.0 - amount) * boostRelease;
            if (amount > allowed)
                amount = allowed;

            for (unsigned channel = 0; channel < channels; ++channel)
                samples[channel] += amount * added[channel];
        }

        // 3. エフェクト（2 チャンネルのときだけ）。
        if (anyEffect)
        {
            width += (targetWidth - width) * gainStep;
            reverbLevel += (targetReverb - reverbLevel) * gainStep;

            // 左右の和と差に分ける。広がりは差を強め、和を少し下げる。
            // リバーブに入れるのは、広がりで下げる前の和。
            const double sum2 = 0.5 * (samples[0] + samples[1]);
            const double mid = sum2 * (1.0 - kWidthMidCut * width);
            const double side = 0.5 * (samples[0] - samples[1]) * (1.0 + kWidthSideBoost * width);
            double effected[2] = {mid + side, mid - side};

            if (reverbOn)
            {
                const float in = static_cast<float>(sum2);
                for (int s = 0; s < 2; ++s)
                {
                    // 櫛形のフィルタを並べてかける。戻す音は、高い音を落としてから戻す。
                    float sum = 0.0f;
                    for (int i = 0; i < kReverbCombs; ++i)
                    {
                        float* buffer = reverb_->comb[s][i];
                        int& index = combIndex_[s][i];
                        const float delayed = buffer[index];
                        float filtered = delayed * (1.0f - damp) + combFilter_[s][i] * damp;
                        // 無音が続いたときの、ごく小さい値（非正規化数）は 0 に落とす。
                        if (filtered < 1e-20f && filtered > -1e-20f)
                            filtered = 0.0f;
                        combFilter_[s][i] = filtered;
                        float stored = in + filtered * feedback;
                        if (stored < 1e-20f && stored > -1e-20f)
                            stored = 0.0f;
                        buffer[index] = stored;
                        if (++index >= combLength_[s][i])
                            index = 0;
                        sum += delayed;
                    }
                    // 全域通過のフィルタを直列にかける。
                    for (int i = 0; i < kReverbAllpasses; ++i)
                    {
                        float* buffer = reverb_->allpass[s][i];
                        int& index = allpassIndex_[s][i];
                        const float delayed = buffer[index];
                        float stored = sum + delayed * allpassGain;
                        if (stored < 1e-20f && stored > -1e-20f)
                            stored = 0.0f;
                        buffer[index] = stored;
                        if (++index >= allpassLength_[s][i])
                            index = 0;
                        sum = delayed - sum;
                    }
                    effected[s] += reverbLevel * kReverbWetGain * static_cast<double>(sum);
                }
            }

            // 出力 = エフェクトの前 + 割合 x (エフェクトの後 - 前)。どちらのチャンネルも上限を超えない、
            // いちばん大きい割合を求める。
            double allowed = 1.0;
            for (int s = 0; s < 2; ++s)
            {
                const double change = effected[s] - samples[s];
                const double out = samples[s] + allowed * change;
                if (out > kCeiling)
                    allowed = (change > 0.0 && samples[s] < kCeiling) ? (kCeiling - samples[s]) / change : 0.0;
                else if (out < -kCeiling)
                    allowed = (change < 0.0 && samples[s] > -kCeiling) ? (-kCeiling - samples[s]) / change : 0.0;
            }
            effectAmount += (1.0 - effectAmount) * effectRelease;
            if (effectAmount > allowed)
                effectAmount = allowed;
            for (int s = 0; s < 2; ++s)
                samples[s] += effectAmount * (effected[s] - samples[s]);
        }

        for (unsigned channel = 0; channel < channels; ++channel)
            output[frame * channels + channel] = static_cast<float>(samples[channel]);
    }

    boostAmount_ = anyLimited ? amount : 1.0;
    effectAmount_ = anyEffect ? effectAmount : 1.0;
    currentWidth_ = (fabs(targetWidth - width) < 1e-9) ? targetWidth : width;
    // リバーブは、聞こえない大きさ（-80 dB）まで来たら目標に合わせる。0 に戻したあと、早く止まるように
    // （止まれば、次にかけるときに、覚えている音を消してから始める）。
    currentReverb_ = (fabs(targetReverb - reverbLevel) < 1e-4) ? targetReverb : reverbLevel;

    // 目標にほぼ着いたら、ぴったり合わせる（いつまでも端数を追いかけない）。
    if (fabs(targetGain - gain) < 1e-9)
        gain = targetGain;
    currentGain_ = gain;

    // 無音が続くと状態がごく小さい値（非正規化数）になり、計算が極端に遅くなる。0 に落とす。
    for (int band = 0; band < bandCount; ++band)
    {
        for (unsigned channel = 0; channel < channels; ++channel)
        {
            if (fabs(z1_[band][channel]) < 1e-30)
                z1_[band][channel] = 0.0;
            if (fabs(z2_[band][channel]) < 1e-30)
                z2_[band][channel] = 0.0;
        }
    }
}

} // namespace eq
