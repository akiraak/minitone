// フィルタの計算と設定の読み取りの単体テスト。Windows の音のエンジンは使わない。
// WSL の g++ でもビルドできるよう、標準の関数（strncat など）を使う。MSVC の警告は止める。
#define _CRT_SECURE_NO_WARNINGS
#include "../src/Dsp.h"

#include <initializer_list>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(condition, ...)    \
    do                           \
    {                            \
        if (condition)           \
        {                        \
            printf("ok   ");     \
        }                        \
        else                     \
        {                        \
            printf("FAIL ");     \
            ++g_failures;        \
        }                        \
        printf(__VA_ARGS__);     \
        printf("\n");            \
    } while (0)

static const double kPi = 3.14159265358979323846;

static eq::Settings Parse(const char* text)
{
    return eq::ParseSettings(text, strlen(text));
}

// 正弦波を通し、落ち着いたあとの出力の大きさを入力との比（dB）で返す。
static double MeasureGainDb(const eq::Settings& settings, double sampleRate, double frequencyHz, unsigned channels)
{
    eq::Processor processor;
    processor.Configure(settings, sampleRate, channels);

    const unsigned total = static_cast<unsigned>(sampleRate * 2.0);
    const unsigned block = 480;
    static float input[480 * eq::kMaxChannels];
    static float output[480 * eq::kMaxChannels];
    double sumIn = 0.0;
    double sumOut = 0.0;

    for (unsigned start = 0; start < total; start += block)
    {
        for (unsigned i = 0; i < block; ++i)
        {
            float value = static_cast<float>(0.1 * sin(2.0 * kPi * frequencyHz * (start + i) / sampleRate));
            for (unsigned c = 0; c < channels; ++c)
                input[i * channels + c] = value;
        }
        processor.Process(input, output, block);
        if (start >= total / 2) // 後ろ半分だけを測る
        {
            for (unsigned i = 0; i < block; ++i)
            {
                // 最後のチャンネルで測る（チャンネルごとの状態が混ざっていないことも確かめる）。
                sumIn += static_cast<double>(input[i * channels + channels - 1]) * input[i * channels + channels - 1];
                sumOut += static_cast<double>(output[i * channels + channels - 1]) * output[i * channels + channels - 1];
            }
        }
    }
    return 10.0 * log10(sumOut / sumIn);
}

static void TestParse()
{
    eq::Settings s = Parse("enabled=1\npreamp=-3.5\nband=1000,4.5,1.41\nband=60, -6 , 0.7\n");
    CHECK(s.enabled && s.preampDb == -3.5 && s.bandCount == 2, "parse: basic file (bands=%d)", s.bandCount);
    CHECK(s.bands[0].frequencyHz == 1000.0 && s.bands[0].gainDb == 4.5 && s.bands[0].q == 1.41, "parse: first band");
    CHECK(s.bands[1].frequencyHz == 60.0 && s.bands[1].gainDb == -6.0 && s.bands[1].q == 0.7,
          "parse: spaces around numbers");

    s = Parse("\xEF\xBB\xBF" "enabled=1\r\n# comment\r\n\r\nband=100,3,1\r\n");
    CHECK(s.enabled && s.bandCount == 1, "parse: BOM, CRLF, comment and empty lines");

    s = Parse("");
    CHECK(!s.enabled && s.bandCount == 0 && s.preampDb == 0.0, "parse: empty text is bypass");

    s = eq::ParseSettings(nullptr, 0);
    CHECK(!s.enabled && s.bandCount == 0, "parse: null text is bypass");

    s = Parse("enabled=1\nband=abc,1,1\nband=1000,1\nband=1000,99,1\nband=5,1,1\nband=1000,1,0\nband=1000,nan,1\n"
              "band=1000,1,1x\npreamp=1000\ngarbage\n=\nband=2000,2,2\n");
    CHECK(s.bandCount == 1 && s.bands[0].frequencyHz == 2000.0 && s.preampDb == 0.0,
          "parse: broken and out-of-range lines are dropped (bands=%d)", s.bandCount);

    s = Parse("enabled=1\nvolume=1.25\nlowshelf=150,6,0.707\nhighshelf=5000,-4,0.707\nband=1000,2,1\n");
    CHECK(s.volume == 1.25 && s.bandCount == 3 && s.bands[0].type == eq::BandType::LowShelf &&
              s.bands[1].type == eq::BandType::HighShelf && s.bands[2].type == eq::BandType::Peaking,
          "parse: volume, lowshelf, highshelf");
    s = Parse("enabled=1\nvolume=-1\n");
    CHECK(s.volume == 1.0, "parse: negative volume is dropped");
    s = Parse("enabled=1\nvolume=99\n");
    CHECK(s.volume == 1.0, "parse: volume above the limit is dropped");
    CHECK(Parse("").volume == 1.0, "parse: default volume is 1.0");

    char many[4096] = "enabled=1\n";
    for (int i = 0; i < 40; ++i)
        strncat(many, "band=1000,1,1\n", sizeof(many) - strlen(many) - 1);
    s = Parse(many);
    CHECK(s.bandCount == eq::kMaxBands, "parse: bands are capped at %d", eq::kMaxBands);

    s = Parse("enabled=1\nband=1000,3,1"); // 最後に改行が無い
    CHECK(s.bandCount == 1, "parse: last line without newline");
}

static void TestResponse()
{
    eq::Settings s = Parse("enabled=1\nband=1000,6,1.41\n");
    double center = MeasureGainDb(s, 48000.0, 1000.0, 2);
    double low = MeasureGainDb(s, 48000.0, 50.0, 2);
    double high = MeasureGainDb(s, 48000.0, 15000.0, 2);
    CHECK(fabs(center - 6.0) < 0.05, "peaking +6 dB at 1 kHz: center = %.3f dB", center);
    CHECK(fabs(low) < 0.1 && fabs(high) < 0.1, "peaking: far frequencies unchanged (%.3f dB, %.3f dB)", low, high);

    s = Parse("enabled=1\nband=100,-9,2\n");
    center = MeasureGainDb(s, 44100.0, 100.0, 2);
    CHECK(fabs(center + 9.0) < 0.05, "peaking -9 dB at 100 Hz, 44.1 kHz: center = %.3f dB", center);

    s = Parse("enabled=1\npreamp=-6\n");
    double gain = MeasureGainDb(s, 48000.0, 440.0, 2);
    CHECK(fabs(gain + 6.0) < 0.01, "preamp -6 dB only: %.3f dB", gain);

    s = Parse("enabled=1\npreamp=-3\nband=1000,6,1.41\nband=1000,-6,1.41\n");
    gain = MeasureGainDb(s, 48000.0, 1000.0, 6);
    CHECK(fabs(gain + 3.0) < 0.05, "opposite bands cancel, 6 channels: %.3f dB", gain);

    s = Parse("enabled=1\nband=30000,6,1\n");
    gain = MeasureGainDb(s, 48000.0, 1000.0, 2);
    CHECK(fabs(gain) < 0.001, "band above Nyquist is ignored: %.3f dB", gain);

    // Bass のツマミ: 低い側だけが上がり、高い側は変わらない。
    s = Parse("enabled=1\nlowshelf=150,8,0.707\n");
    low = MeasureGainDb(s, 48000.0, 20.0, 2);
    double middle = MeasureGainDb(s, 48000.0, 150.0, 2);
    high = MeasureGainDb(s, 48000.0, 5000.0, 2);
    CHECK(fabs(low - 8.0) < 0.2, "low shelf +8 dB at 150 Hz: 20 Hz = %.3f dB", low);
    CHECK(fabs(middle - 4.0) < 0.2, "low shelf: half the gain at the corner (%.3f dB)", middle);
    CHECK(fabs(high) < 0.1, "low shelf: 5 kHz unchanged (%.3f dB)", high);

    // Treble のツマミ: 高い側だけが下がり、低い側は変わらない。
    s = Parse("enabled=1\nhighshelf=5000,-10,0.707\n");
    low = MeasureGainDb(s, 44100.0, 100.0, 2);
    middle = MeasureGainDb(s, 44100.0, 5000.0, 2);
    high = MeasureGainDb(s, 44100.0, 20000.0, 2);
    CHECK(fabs(low) < 0.1, "high shelf -10 dB at 5 kHz: 100 Hz unchanged (%.3f dB)", low);
    CHECK(fabs(middle + 5.0) < 0.2, "high shelf: half the gain at the corner (%.3f dB)", middle);
    CHECK(fabs(high + 10.0) < 0.2, "high shelf: 20 kHz = %.3f dB", high);

    // Volume のツマミ: 150% は +3.52 dB、50% は -6.02 dB、0% は無音。
    gain = MeasureGainDb(Parse("enabled=1\nvolume=1.5\n"), 48000.0, 440.0, 2);
    CHECK(fabs(gain - 3.5218) < 0.01, "volume 150%%: %.3f dB", gain);
    gain = MeasureGainDb(Parse("enabled=1\nvolume=0.5\npreamp=-6\n"), 48000.0, 440.0, 2);
    CHECK(fabs(gain + 12.0206) < 0.01, "volume 50%% with preamp -6 dB: %.3f dB", gain);
    {
        eq::Processor muted;
        muted.Configure(Parse("enabled=1\nvolume=0\n"), 48000.0, 2);
        float in[64];
        float out[64];
        for (int i = 0; i < 64; ++i)
        {
            in[i] = 0.5f;
            out[i] = 9.0f;
        }
        muted.Process(in, out, 32);
        bool silent = true;
        for (int i = 0; i < 64; ++i)
            silent = silent && out[i] == 0.0f;
        CHECK(!muted.IsBypassed() && silent, "volume 0%% is silence");
    }
}

static void TestBypass()
{
    float input[256];
    float output[256];
    for (int i = 0; i < 256; ++i)
        input[i] = static_cast<float>(i % 31) / 31.0f - 0.5f;

    eq::Processor processor;
    processor.Configure(Parse("enabled=0\npreamp=-6\nband=1000,6,1\n"), 48000.0, 2);
    memset(output, 0, sizeof(output));
    processor.Process(input, output, 128);
    CHECK(processor.IsBypassed() && memcmp(input, output, sizeof(input)) == 0, "enabled=0 is bit-exact pass-through");

    processor.Configure(Parse("enabled=1\nband=1000,0,1\n"), 48000.0, 2);
    memset(output, 0, sizeof(output));
    processor.Process(input, output, 128);
    CHECK(processor.IsBypassed() && memcmp(input, output, sizeof(input)) == 0,
          "enabled=1 with only 0 dB bands is bit-exact pass-through");

    processor.Configure(Parse("enabled=1\npreamp=-6\n"), 48000.0, 16);
    CHECK(processor.IsBypassed(), "more than %d channels is bypassed", eq::kMaxChannels);

    eq::Processor fresh;
    CHECK(fresh.IsBypassed(), "a new processor is bypassed until configured");
}

static void TestStability()
{
    // 全部のバンドを最大まで上げ、大きな入力を長く通しても、有限の値に収まること。
    char text[2048] = "enabled=1\npreamp=24\n";
    const double frequencies[] = {31.25, 62.5, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    for (double f : frequencies)
    {
        char line[64];
        snprintf(line, sizeof(line), "band=%.2f,24,20\n", f);
        strncat(text, line, sizeof(text) - strlen(text) - 1);
    }
    eq::Processor processor;
    processor.Configure(Parse(text), 48000.0, 2);

    static float buffer[960];
    bool finite = true;
    unsigned seed = 12345;
    for (int block = 0; block < 500 && finite; ++block)
    {
        for (int i = 0; i < 960; ++i)
        {
            seed = seed * 1664525u + 1013904223u;
            buffer[i] = static_cast<float>(static_cast<int>(seed >> 8) % 20001 - 10000) / 10000.0f;
        }
        processor.Process(buffer, buffer, 480); // 同じバッファで処理する
        for (int i = 0; i < 960; ++i)
        {
            if (!(buffer[i] == buffer[i]) || fabs(buffer[i]) > 1e12f)
                finite = false;
        }
    }
    CHECK(finite, "extreme settings with full-scale noise stay finite");

    // 設定を動かしても状態を引き継ぎ、出力が跳ねないこと。
    eq::Processor moving;
    double worstJump = 0.0;
    float previous = 0.0f;
    static float in[960];
    static float out[960];
    unsigned position = 0;
    for (int step = 0; step < 60; ++step)
    {
        char moved[64];
        snprintf(moved, sizeof(moved), "enabled=1\nband=1000,%.1f,1.41\n", 1.0 + step * 0.1);
        moving.Configure(Parse(moved), 48000.0, 2);
        for (int i = 0; i < 480; ++i, ++position)
        {
            float value = static_cast<float>(0.1 * sin(2.0 * kPi * 1000.0 * position / 48000.0));
            in[i * 2] = value;
            in[i * 2 + 1] = value;
        }
        moving.Process(in, out, 480);
        for (int i = 0; i < 480; ++i)
        {
            if (step > 0 || i > 0)
            {
                double jump = fabs(static_cast<double>(out[i * 2]) - previous);
                if (jump > worstJump)
                    worstJump = jump;
            }
            previous = out[i * 2];
        }
    }
    // 1 kHz / 48 kHz の正弦波は、隣のサンプルとの差が振幅の約 13% まで。振幅は最大でも 0.1 x 2.3 倍。
    CHECK(worstJump < 0.05, "moving a band while playing does not click (largest step = %.4f)", worstJump);

    // 音量を一気に変えても、出力が跳ねずになめらかに動くこと。
    eq::Processor volume;
    volume.Configure(Parse("enabled=1\nvolume=0.2\n"), 48000.0, 2);
    worstJump = 0.0;
    position = 0;
    previous = 0.0f;
    float last = 0.0f;
    for (int step = 0; step < 20; ++step)
    {
        if (step == 5)
            volume.Configure(Parse("enabled=1\nvolume=1.5\n"), 48000.0, 2);
        for (int i = 0; i < 480; ++i, ++position)
        {
            float value = static_cast<float>(0.5 * sin(2.0 * kPi * 100.0 * position / 48000.0));
            in[i * 2] = value;
            in[i * 2 + 1] = value;
        }
        volume.Process(in, out, 480);
        for (int i = 0; i < 480; ++i)
        {
            double jump = fabs(static_cast<double>(out[i * 2]) - previous);
            if (jump > worstJump)
                worstJump = jump;
            previous = out[i * 2];
        }
        last = out[479 * 2] / in[479 * 2];
    }
    // 100 Hz / 48 kHz、振幅 0.75 の正弦波そのものの最大の差は約 0.01。
    CHECK(worstJump < 0.02, "a sudden volume change is smoothed (largest step = %.4f)", worstJump);
    CHECK(fabs(last - 1.5f) < 0.001f, "the volume settles at the new value (x %.4f)", last);
}

// 上げ幅を自動で抑える機能（limit=1）。
static void TestLimitBoost()
{
    static float in[960];
    static float out[960];

    eq::Settings parsed = Parse("enabled=1\nlimit=1\nlowshelf=150,20,0.707\n");
    CHECK(parsed.limitBoost, "parse: limit=1");
    CHECK(!Parse("enabled=1\nlowshelf=150,20,0.707\n").limitBoost, "parse: limit is off by default");

    // 小さい音は、設定どおりに上がる（抑えない）。
    double quiet = 0.0;
    {
        eq::Processor processor;
        processor.Configure(parsed, 48000.0, 2);
        double sumIn = 0.0, sumOut = 0.0;
        for (int block = 0; block < 200; ++block)
        {
            for (int i = 0; i < 480; ++i)
            {
                float v = static_cast<float>(0.01 * sin(2.0 * kPi * 40.0 * (block * 480 + i) / 48000.0));
                in[i * 2] = in[i * 2 + 1] = v;
            }
            processor.Process(in, out, 480);
            if (block >= 100)
                for (int i = 0; i < 480; ++i)
                {
                    sumIn += static_cast<double>(in[i * 2]) * in[i * 2];
                    sumOut += static_cast<double>(out[i * 2]) * out[i * 2];
                }
        }
        quiet = 10.0 * log10(sumOut / sumIn);
    }
    CHECK(fabs(quiet - 20.0) < 0.3, "limit: a quiet 40 Hz tone still gets the full boost (%.2f dB)", quiet);

    // 上限いっぱいの低音に +20 dB: 出力は上限を超えない。抑えないと 10 倍になる。
    {
        eq::Processor limited;
        eq::Processor unlimited;
        limited.Configure(parsed, 48000.0, 2);
        unlimited.Configure(Parse("enabled=1\nlowshelf=150,20,0.707\n"), 48000.0, 2);
        double peakLimited = 0.0, peakUnlimited = 0.0;
        for (int block = 0; block < 100; ++block)
        {
            for (int i = 0; i < 480; ++i)
            {
                float v = static_cast<float>(0.9 * sin(2.0 * kPi * 40.0 * (block * 480 + i) / 48000.0));
                in[i * 2] = in[i * 2 + 1] = v;
            }
            limited.Process(in, out, 480);
            for (int i = 0; i < 960; ++i)
                if (fabs(out[i]) > peakLimited)
                    peakLimited = fabs(out[i]);
            unlimited.Process(in, out, 480);
            for (int i = 0; i < 960; ++i)
                if (fabs(out[i]) > peakUnlimited)
                    peakUnlimited = fabs(out[i]);
        }
        CHECK(peakLimited <= eq::kCeiling + 1e-6, "limit: a loud 40 Hz tone stays under the ceiling (peak = %.4f)",
              peakLimited);
        CHECK(peakLimited >= 0.9, "limit: the loud tone is not turned down below its input level (peak = %.4f)",
              peakLimited);
        CHECK(peakUnlimited > 5.0, "limit off: the same tone goes far over full scale (peak = %.2f)", peakUnlimited);
    }

    // 低音と高音を両方 +20 dB、上限に近い雑音: 出力は上限を超えない。チャンネルごとに違う信号。
    {
        eq::Processor processor;
        processor.Configure(Parse("enabled=1\nlimit=1\npreamp=-6\nlowshelf=150,20,0.707\nhighshelf=5000,20,0.707\n"),
                            44100.0, 2);
        unsigned seed = 777;
        double peak = 0.0;
        for (int block = 0; block < 400; ++block)
        {
            for (int i = 0; i < 960; ++i)
            {
                seed = seed * 1664525u + 1013904223u;
                in[i] = static_cast<float>(static_cast<int>(seed >> 8) % 20001 - 10000) / 10000.0f * 1.9f;
            }
            processor.Process(in, out, 480);
            for (int i = 0; i < 960; ++i)
                if (fabs(out[i]) > peak)
                    peak = fabs(out[i]);
        }
        CHECK(peak <= eq::kCeiling + 1e-6, "limit: bass and treble +20 dB on near-full-scale noise stay under the ceiling (peak = %.4f)", peak);
    }

    // 大きい中音（1 kHz）は、低音を上げても下がらない。全体の音量を下げていないことの確認。
    {
        eq::Processor processor;
        processor.Configure(parsed, 48000.0, 2);
        double sumIn = 0.0, sumOut = 0.0;
        for (int block = 0; block < 200; ++block)
        {
            for (int i = 0; i < 480; ++i)
            {
                float v = static_cast<float>(0.9 * sin(2.0 * kPi * 1000.0 * (block * 480 + i) / 48000.0));
                in[i * 2] = in[i * 2 + 1] = v;
            }
            processor.Process(in, out, 480);
            if (block >= 100)
                for (int i = 0; i < 480; ++i)
                {
                    sumIn += static_cast<double>(in[i * 2]) * in[i * 2];
                    sumOut += static_cast<double>(out[i * 2]) * out[i * 2];
                }
        }
        double middle = 10.0 * log10(sumOut / sumIn);
        CHECK(fabs(middle) < 0.2, "limit: a loud 1 kHz tone keeps its level when the bass is boosted (%.3f dB)", middle);
    }

    // 下げているバンドは抑える対象にしない（ふつうのフィルタと同じ結果になる）。
    {
        double a = MeasureGainDb(Parse("enabled=1\nlimit=1\nhighshelf=5000,-10,0.707\n"), 48000.0, 20000.0, 2);
        double b = MeasureGainDb(Parse("enabled=1\nhighshelf=5000,-10,0.707\n"), 48000.0, 20000.0, 2);
        CHECK(fabs(a - b) < 1e-9, "limit: cuts are not affected (%.3f dB)", a);
    }

    // 抑えたあと、音が小さくなれば上げ幅は元に戻る。
    {
        eq::Processor processor;
        processor.Configure(parsed, 48000.0, 2);
        double sumIn = 0.0, sumOut = 0.0;
        for (int block = 0; block < 400; ++block)
        {
            const double level = (block < 100) ? 0.9 : 0.01; // 1 秒大きく鳴らし、そのあと小さくする
            for (int i = 0; i < 480; ++i)
            {
                float v = static_cast<float>(level * sin(2.0 * kPi * 40.0 * (block * 480 + i) / 48000.0));
                in[i * 2] = in[i * 2 + 1] = v;
            }
            processor.Process(in, out, 480);
            if (block >= 300) // 小さくしてから 2 秒後
                for (int i = 0; i < 480; ++i)
                {
                    sumIn += static_cast<double>(in[i * 2]) * in[i * 2];
                    sumOut += static_cast<double>(out[i * 2]) * out[i * 2];
                }
        }
        double recovered = 10.0 * log10(sumOut / sumIn);
        CHECK(fabs(recovered - 20.0) < 0.3, "limit: the boost comes back after the loud part ends (%.2f dB)", recovered);
    }
}

// 左だけに正弦波を入れ（右は無音）、落ち着いたあとの左右の出力の大きさを、入力との比で返す。
// mono が true なら、左右に同じ音を入れる。
static void MeasureStereo(const eq::Settings& settings, double frequencyHz, bool mono, double* left, double* right)
{
    const double sampleRate = 48000.0;
    eq::Processor processor;
    processor.Configure(settings, sampleRate, 2);
    static float input[480 * 2];
    static float output[480 * 2];
    double sumIn = 0.0, sumLeft = 0.0, sumRight = 0.0;
    for (unsigned start = 0; start < 48000; start += 480)
    {
        for (unsigned i = 0; i < 480; ++i)
        {
            float value = static_cast<float>(0.1 * sin(2.0 * kPi * frequencyHz * (start + i) / sampleRate));
            input[i * 2] = value;
            input[i * 2 + 1] = mono ? value : 0.0f;
        }
        processor.Process(input, output, 480);
        if (start >= 24000)
        {
            for (unsigned i = 0; i < 480; ++i)
            {
                sumIn += static_cast<double>(input[i * 2]) * input[i * 2];
                sumLeft += static_cast<double>(output[i * 2]) * output[i * 2];
                sumRight += static_cast<double>(output[i * 2 + 1]) * output[i * 2 + 1];
            }
        }
    }
    *left = sqrt(sumLeft / sumIn);
    *right = sqrt(sumRight / sumIn);
}

static eq::Settings EffectSettings(double width, double reverb)
{
    eq::Settings settings = eq::BypassSettings();
    settings.enabled = true;
    settings.width = width;
    settings.reverb = reverb;
    return settings;
}

static void TestEffects()
{
    // 設定の読み取り。
    {
        eq::Settings settings = Parse("enabled=1\nwidth=0.4\nreverb = 1\n");
        CHECK(settings.width == 0.4 && settings.reverb == 1.0, "effects: the lines are read (%.2f %.2f)", settings.width,
              settings.reverb);
        settings = Parse("enabled=1\nwidth=1.5\nreverb=abc\n");
        CHECK(settings.width == 0.0 && settings.reverb == 0.0, "effects: out-of-range lines are dropped");
        settings = Parse("enabled=1\nlowshelf=150,6.0,0.707\ncrossfeed=0.5\n");
        CHECK(settings.width == 0.0 && settings.reverb == 0.0 && settings.bandCount == 1,
              "effects: a file without the lines, or with a line of a removed effect, means no effects");
    }

    // 全部 0 なら素通し。切ってあるとき、2 チャンネルでないときも素通し。
    {
        eq::Processor processor;
        processor.Configure(EffectSettings(0.0, 0.0), 48000.0, 2);
        CHECK(processor.IsBypassed(), "effects: all zero is a bypass");
        processor.Configure(EffectSettings(0.5, 0.0), 48000.0, 2);
        CHECK(!processor.IsBypassed(), "effects: width alone turns the processing on");
        eq::Settings off = EffectSettings(1.0, 1.0);
        off.enabled = false;
        processor.Configure(off, 48000.0, 2);
        CHECK(processor.IsBypassed(), "effects: disabled is a bypass");
        processor.Configure(EffectSettings(1.0, 1.0), 48000.0, 6);
        CHECK(processor.IsBypassed(), "effects: 6 channels are left alone");
        processor.Configure(EffectSettings(1.0, 1.0), 48000.0, 1);
        CHECK(processor.IsBypassed(), "effects: 1 channel is left alone");
    }

    double left = 0.0, right = 0.0;

    // 広がり: 左右の差が 3 倍、和が 0.7 倍。左だけの音（和 0.5、差 0.5）は、左が 0.35 + 1.5、右に逆向きの 1.5 - 0.35。
    MeasureStereo(EffectSettings(1.0, 0.0), 1000.0, false, &left, &right);
    CHECK(fabs(left - 1.85) < 0.01 && fabs(right - 1.15) < 0.01, "width: a left-only tone spreads (%.3f, %.3f)", left, right);
    MeasureStereo(EffectSettings(0.5, 0.0), 1000.0, false, &left, &right);
    CHECK(fabs(left - 1.425) < 0.01 && fabs(right - 0.575) < 0.01, "width: half strength (%.3f, %.3f)", left, right);
    // 左右が同じ音は、0.7 倍になる（まんなかの音を少し下げて、左右の音を目立たせる）。
    MeasureStereo(EffectSettings(1.0, 0.0), 1000.0, true, &left, &right);
    CHECK(fabs(left - 0.7) < 1e-3 && fabs(right - 0.7) < 1e-3, "width: a centered tone drops to 0.7 (%.4f, %.4f)", left, right);

    // リバーブ: 短い音のあとに響きが残り、やがて消える。値は有限のまま。
    for (double sampleRate : {44100.0, 48000.0, 192000.0, 384000.0})
    {
        eq::Processor processor;
        processor.Configure(EffectSettings(0.0, 0.5), sampleRate, 2);
        static float buffer[480 * 2];
        double early = 0.0, late = 0.0;
        bool finite = true;
        const unsigned blocks = static_cast<unsigned>(sampleRate * 8.0) / 480;
        for (unsigned block = 0; block < blocks; ++block)
        {
            for (unsigned i = 0; i < 480 * 2; ++i)
                buffer[i] = (block == 0) ? 0.5f : 0.0f; // 最初の 480 サンプルだけ音がある
            processor.Process(buffer, buffer, 480);
            for (unsigned i = 0; i < 480 * 2; ++i)
            {
                const double value = buffer[i];
                finite = finite && value == value && fabs(value) < 10.0;
                const double seconds = block * 480 / sampleRate;
                if (seconds > 0.2 && seconds < 0.4)
                    early += value * value;
                if (seconds > 7.0)
                    late += value * value;
            }
        }
        CHECK(finite && early > 1e-6 && late < early * 1e-9,
              "reverb: a tail follows and dies out at %.0f Hz (early %.2e, late %.2e)", sampleRate, early, late);
    }

    // 強さを 0 に戻したあとに、もう一度かけても、前の響きが出てこない。
    {
        eq::Processor processor;
        processor.Configure(EffectSettings(0.0, 1.0), 48000.0, 2);
        static float buffer[480 * 2];
        for (unsigned block = 0; block < 50; ++block)
        {
            for (unsigned i = 0; i < 480 * 2; ++i)
                buffer[i] = static_cast<float>(0.3 * sin(0.05 * i));
            processor.Process(buffer, buffer, 480);
        }
        // 0 にするとき、電源は入ったままにする（BASS を足して、素通しにならないようにする）。
        eq::Settings none = Parse("enabled=1\nlowshelf=150,6.0,0.707\n");
        processor.Configure(none, 48000.0, 2);
        for (unsigned block = 0; block < 20; ++block)
        {
            memset(buffer, 0, sizeof(buffer));
            processor.Process(buffer, buffer, 480);
        }
        eq::Settings again = none;
        again.reverb = 1.0;
        processor.Configure(again, 48000.0, 2);
        double peak = 0.0;
        for (unsigned block = 0; block < 100; ++block)
        {
            memset(buffer, 0, sizeof(buffer));
            processor.Process(buffer, buffer, 480);
            for (unsigned i = 0; i < 480 * 2; ++i)
                peak = fmax(peak, fabs(buffer[i]));
        }
        CHECK(peak < 1e-4, "reverb: turning it back on does not replay the old tail (peak %.2e)", peak);
    }

    // 上限: 入力が上限以下なら、エフェクトを全部いっぱいにかけても、出力は上限以下。
    {
        eq::Processor processor;
        processor.Configure(EffectSettings(1.0, 1.0), 48000.0, 2);
        static float input[480 * 2];
        static float output[480 * 2];
        unsigned seed = 12345;
        double peak = 0.0;
        double difference = 0.0;
        for (unsigned block = 0; block < 400; ++block)
        {
            for (unsigned i = 0; i < 480 * 2; ++i)
            {
                seed = seed * 1664525u + 1013904223u;
                // 左右で別々の、上限いっぱいまでの雑音。途中に小さい音の区間を入れる。
                const double level = (block / 100) % 2 == 0 ? 0.98 : 0.05;
                input[i] = static_cast<float>(level * (static_cast<double>(seed >> 8) / 8388608.0 - 1.0));
            }
            processor.Process(input, output, 480);
            for (unsigned i = 0; i < 480 * 2; ++i)
            {
                peak = fmax(peak, fabs(output[i]));
                difference = fmax(difference, fabs(output[i] - input[i]));
            }
        }
        CHECK(peak <= eq::kCeiling + 1e-6, "effects: the output stays under the ceiling (peak %.4f)", peak);
        CHECK(difference > 0.01, "effects: and they are still applied (difference %.3f)", difference);
    }
}

int main()
{
    TestEffects();
    TestLimitBoost();
    TestParse();
    TestResponse();
    TestBypass();
    TestStability();
    printf("\n%s (%d failure%s)\n", g_failures == 0 ? "PASS" : "FAIL", g_failures, g_failures == 1 ? "" : "s");
    return g_failures == 0 ? 0 : 1;
}
