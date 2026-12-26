#pragma once
#include <algorithm>
#include <cmath>

// Режим WARM: мягкое насыщение параллельно основному сигналу.
struct Warm
{
    struct Pole   // простой ФНЧ 6 дБ/окт
    {
        double a = 1, z = 0;
        void set (double hz, double fs) { a = 1 - std::exp (-6.283185307 * hz / fs); z = 0; }
        double lp (double x) { return z += a * (x - z); }
        double hp (double x) { return x - lp (x); }
    };
    Pole in1, in2, inLp, out1, out2, outLp, air;

    void prepare (double fs)
    {
        in1.set (220, fs); in2.set (220, fs); inLp.set (2500, fs);     // что насыщаем
        out1.set (150, fs); out2.set (150, fs); outLp.set (9000, fs);  // где звучат гармоники
        air.set (7000, fs);                                            // смягчение верха
    }
    double process (double x)
    {
        const double s = inLp.lp (in2.hp (in1.hp (x)));   // бас и верх почти не попадают
        const double drive = 1.8, bias = 0.2, t = std::tanh (bias);   // bias даёт 2-ю гармонику
        const double sat = (std::tanh (drive * s + bias) - t) / (drive * (1 - t * t));
        const double h = outLp.lp (out2.hp (out1.hp (sat - s)));      // только добавка, без DC и низа
        const double y = x + h;
        return y - 0.11 * air.hp (y);             // около -1 дБ на самом верху
    }
};

// Компрессор в стиле 1176: фиксированный порог, детектор по выходу (feedback).
struct Fet76
{
    float inDb = 18, outDb = 0, attack = 3, release = 5, hpfHz = 19;
    int ratioIdx = 0;              // 4, 8, 12, 20, All
    bool warm = false;
    double warmMix = 0;
    Warm sat[2];
    double fs = 44100, gr = 0;     // gr = подавление в дБ
    double s1[2] {}, s2[2] {}, inG = 1, outG = 1;

    void prepare (double sr)
    {
        fs = sr; gr = 0;
        for (int c = 0; c < 2; ++c) s1[c] = s2[c] = 0;
        for (auto& w : sat) w.prepare (sr);
        warmMix = warm ? 1 : 0;
        inG = std::pow (10.0, inDb / 20); outG = std::pow (10.0, outDb / 20);
    }

    void process (float* l, float* r, int n)   // r == nullptr для моно
    {
        const bool all = ratioIdx == 4;
        const double ratios[] { 4, 8, 12, 20, 20 };
        const double k = ratios[ratioIdx] - 1, thr = all ? -24 : -18;
        const double atk = 800e-6 * std::pow (20.0 / 800, (attack - 1) / 6.0);   // 800..20 мкс
        const double rel = 1.1 * std::pow (50.0 / 1100, (release - 1) / 6.0);    // 1100..50 мс
        const double ca = 1 / (atk * fs), cr = std::exp (-1 / (rel * fs));
        const double inT = std::pow (10.0, inDb / 20), outT = std::pow (10.0, outDb / 20);
        const double sm = 1 - std::exp (-1 / (0.02 * fs));

        // HPF 12 дБ/окт (Баттерворт), стоит ПОСЛЕ компрессии и не влияет на детектор
        const bool hpOn = hpfHz >= 20;
        const double g = std::tan (3.14159265358979 * std::max (20.0f, hpfHz) / fs);
        const double R = 1.41421356237, d = 1 / (1 + R * g + g * g);
        float* ch[2] { l, r };

        for (int i = 0; i < n; ++i)
        {
            inG += sm * (inT - inG); outG += sm * (outT - outG);
            double x[2] { l[i] * inG, r ? r[i] * inG : 0 };
            const double lvl = 20 * std::log10 (std::max (std::abs (x[0]), std::abs (x[1])) + 1e-9);
            const double over = lvl - thr;

            if (k * std::max (0.0, over - gr) > gr)     // атака (неявная схема, устойчива)
                gr = (gr + ca * k * over) / (1 + ca * (1 + k));
            else                                        // восстановление
            {
                const double t = std::max (0.0, over) * k / (1 + k);
                if (t < gr) gr = t + (gr - t) * cr;
            }

            const double gain = std::pow (10.0, -gr / 20);
            const double drive = all ? 1.8 : 0.5;       // All = больше грязи
            warmMix += sm * ((warm ? 1.0 : 0.0) - warmMix);   // плавно, без щелчков
            if (! warm && warmMix < 1e-6) warmMix = 0;

            for (int c = 0; c < (r ? 2 : 1); ++c)
            {
                double y = std::tanh (x[c] * gain * drive) / drive;
                y += warmMix * (sat[c].process (y) - y);     // при DEFAULT y не меняется
                const double hp = (y - (R + g) * s1[c] - s2[c]) * d;
                const double v1 = g * hp, bp = v1 + s1[c]; s1[c] = bp + v1;
                const double v2 = g * bp, lp = v2 + s2[c]; s2[c] = lp + v2;
                if (hpOn) y = hp;
                ch[c][i] = (float) (y * outG);
            }
        }
    }
};
