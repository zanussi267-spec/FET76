#pragma once
#include <algorithm>
#include <cmath>

// Компрессор в стиле 1176: фиксированный порог, детектор по выходу (feedback).
struct Fet76
{
    float inDb = 18, outDb = 0, attack = 3, release = 5, hpfHz = 19;
    int ratioIdx = 0;              // 4, 8, 12, 20, All
    double fs = 44100, gr = 0;     // gr = подавление в дБ
    double s1[2] {}, s2[2] {}, inG = 1, outG = 1;

    void prepare (double sr)
    {
        fs = sr; gr = 0;
        for (int c = 0; c < 2; ++c) s1[c] = s2[c] = 0;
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

            for (int c = 0; c < (r ? 2 : 1); ++c)
            {
                double y = std::tanh (x[c] * gain * drive) / drive;
                const double hp = (y - (R + g) * s1[c] - s2[c]) * d;
                const double v1 = g * hp, bp = v1 + s1[c]; s1[c] = bp + v1;
                const double v2 = g * bp, lp = v2 + s2[c]; s2[c] = lp + v2;
                if (hpOn) y = hp;
                ch[c][i] = (float) (y * outG);
            }
        }
    }
};
