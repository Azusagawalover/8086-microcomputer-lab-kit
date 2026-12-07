/* Table waveforms use the common DAC emitter and its three time sources. */
static int dac_half_rectified_samples(PartOutput *out, unsigned char *samples, int low, int high)
{
    static const unsigned char positive_sine[] = {
        0, 25, 50, 74, 98, 120, 142, 162,
        180, 197, 212, 225, 236, 244, 250, 254,
        255, 254, 250, 244, 236, 225, 212, 197,
        180, 162, 142, 120, 98, 74, 50, 25
    };
    const int half = (int)sizeof(positive_sine);
    int i;
    for (i = 0; i < half; ++i)
        samples[i] = (unsigned char)(low + ((high - low) * positive_sine[i] + 127) / 255);
    memset(samples + half, low, (size_t)half);
    parts_put(out, PART_WIRE,
        "半波整流（正弦）：前 32 点输出正弦半周，后 32 点保持最低码 %d；峰值 %d。\n", low, high);
    return 2 * half;
}

/* Each ramp owns its first sample. Its end belongs to the next phase. */
static void dac_ramp_samples(unsigned char *samples, int start, int end, unsigned count)
{
    const int sign = end >= start ? 1 : -1;
    const unsigned span = (unsigned)(sign * (end - start));
    unsigned index;
    for (index = 0; index < count; ++index)
        samples[index] = (unsigned char)(start + sign * (int)((span * index + count / 2u) / count));
}

static int dac_trapezoid_samples(PartOutput *out, const PartChoice *item,
                                 unsigned char *samples, int low, int high)
{
    unsigned phase[4] = {25, 25, 25, 25};
    unsigned falling, base;
    if (item->text[1][0] && parse_values(item->text[1], phase, 4, 256u) != 4) {
        out->error = "梯形波请填四项样点数：上升、顶端保持、下降、低位保持。例如 25,25,25,25。";
        return 0;
    }
    if (!phase[0] || !phase[2] || phase[0] + phase[1] + phase[2] + phase[3] > 256u) {
        out->error = "梯形波上升和下降至少各 1 点，四段样点合计最多 256 点。";
        return 0;
    }
    falling = phase[0] + phase[1];
    base = falling + phase[2];
    dac_ramp_samples(samples, low, high, phase[0]);
    memset(samples + phase[0], high, phase[1]);
    dac_ramp_samples(samples + falling, high, low, phase[2]);
    memset(samples + base, low, phase[3]);
    parts_put(out, PART_WIRE,
        "梯形波：上升 %u、顶端保持 %u、下降 %u、低位保持 %u 点；最低码 %d，最高码 %d。\n",
        phase[0], phase[1], phase[2], phase[3], low, high);
    return (int)(base + phase[3]);
}

static int dac_fill_duty_samples(PartOutput *out, unsigned char *samples, int low, int high,
                                 unsigned duty)
{
    memset(samples, high, duty);
    memset(samples + duty, low, 100u - duty);
    parts_put(out, PART_WIRE,
        "指定占空比方波：高电平码 %d 保持 %u%%，低电平码 %d 保持 %u%%；以高电平开始。\n",
        high, duty, low, 100u - duty);
    return 100;
}

static int dac_duty_samples(PartOutput *out, const PartChoice *item,
                            unsigned char *samples, int low, int high)
{
    unsigned duty = 50;
    if ((item->text[1][0] && parse_values(item->text[1], &duty, 1, 99u) != 1) || !duty) {
        out->error = "方波高电平占空比请填 1～99 的整数百分比，例如 25。";
        return 0;
    }
    return dac_fill_duty_samples(out, samples, low, high, duty);
}

static int dac_asymmetric_triangle_samples(PartOutput *out, const PartChoice *item,
                                           unsigned char *samples, int low, int high)
{
    unsigned phase[2] = {200, 100};
    if ((item->text[1][0] && parse_values(item->text[1], phase, 2, 255u) != 2) ||
        !phase[0] || !phase[1]) {
        out->error = "不对称三角波请填上升、下降样点数，各 1～255。例如 200,100。";
        return 0;
    }
    dac_ramp_samples(samples, low, high, phase[0]);
    dac_ramp_samples(samples + phase[0], high, low, phase[1]);
    parts_put(out, PART_WIRE,
        "不对称三角波：上升 %u 点、下降 %u 点；最低码 %d，最高码 %d，峰谷不额外插入平台。\n",
        phase[0], phase[1], low, high);
    return (int)(phase[0] + phase[1]);
}
