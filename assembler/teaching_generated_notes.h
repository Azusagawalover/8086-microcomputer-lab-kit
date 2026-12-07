#ifndef MICROASM_TEACHING_GENERATED_NOTES_H
#define MICROASM_TEACHING_GENERATED_NOTES_H

/* The includer defines TeachingSymbol. All explanations below refer to
 * symbols emitted by the in-house generators in this directory.
 * Look up exact symbols before prefixes. Prefixes are deliberately specific;
 * do not use broad COUNT, TIMER, C_ or PART_ guesses for arbitrary user code.
 */

/* combovars.c: slots 1..8 are generic configured values, not fixed counters. */
#define TEACH_GEN_VAR(n) \
    {"C_VAR_" #n, "组合变量V" #n "，16位无符号数；具体用途由所选规则和变量名称决定。"}, \
    {"C_VAR_PREV_" #n, "V" #n "上次分派变化事件时的快照，用来判断本轮是否改变。"}

/* comboclocks.c: auxiliary timers are numbered 2 and 3. */
#define TEACH_GEN_CLOCK(n) \
    {"C_T" #n "_FIRST", "辅助计时器" #n "的起点，单位为秒。"}, \
    {"C_T" #n "_LAST", "辅助计时器" #n "的终点，单位为秒。"}, \
    {"C_T" #n "_VALUE", "辅助计时器" #n "的当前秒数，朝设定终点递增或递减。"}, \
    {"C_T" #n "_STATE", "辅助计时器" #n "状态：0待机、1运行、2暂停、3到达终点。"}, \
    {"C_T" #n "_TICKS", "辅助计时器" #n "距离下一次增减一秒所剩的主时基拍数。"}, \
    {"C_T" #n "_SKIP", "辅助计时器" #n "启动或恢复前积压的拍数，这些旧拍不参与新计时。"}, \
    {"C_T" #n "_DIRTY", "辅助计时器" #n "刚启动、重置或切换暂停，需要同步积压拍快照。"}, \
    {"C_T" #n "_START", "将辅助计时器" #n "恢复到起点并开始运行。"}, \
    {"C_T" #n "_RESET", "将辅助计时器" #n "恢复到起点并置为待机。"}, \
    {"C_T" #n "_PAUSE", "切换辅助计时器" #n "的运行/暂停状态。"}, \
    {"C_T" #n "_SYNC", "为辅助计时器" #n "记录应跳过的旧拍，再允许正常计时。"}, \
    {"C_T" #n "_TICK", "处理辅助计时器" #n "的一拍；凑满一秒才改变秒数。"}

/* combodelays.c: full-interval mode may use a 32-bit remaining count. */
#define TEACH_GEN_DELAY(n) \
    {"C_DELAY" #n "_LEFT", "单次延时槽" #n "的剩余拍数低16位；完整时长模式还需结合HI字段。"}, \
    {"C_DELAY" #n "_HI", "单次延时槽" #n "剩余拍数的高16位，与LEFT组成32位计数。"}, \
    {"C_DELAY" #n "_SKIP", "延时槽" #n "开始前积压的旧拍，需要先跳过。"}, \
    {"C_DELAY" #n "_DIRTY", "延时槽" #n "刚装入普通延时，等待同步旧拍快照。"}, \
    {"C_DELAY" #n "_FULL", "延时槽" #n "是否采用从新边沿开始累计完整时长的模式。"}, \
    {"C_DELAY" #n "_PHASE", "延时槽" #n "是否还在等待首个新边沿建立完整计时相位。"}, \
    {"C_DELAY" #n "_ARM", "以AX给出的拍数启动或重新装入延时槽" #n "。"}, \
    {"C_DELAY" #n "_ARM_FULL", "以DX:AX给出的32位拍数启动延时槽" #n "，等待新边沿后累计完整时长。"}, \
    {"C_DELAY" #n "_CANCEL", "取消延时槽" #n "，并清除该槽尚未分派的到时事件。"}

/* comboperiodicasm.c: periodic slot layout and states. */
#define TEACH_GEN_PERIODIC(n) \
    {"C_PR" #n "_STATE", "周期任务" #n "状态：0停止、1运行、2暂停。"}, \
    {"C_PR" #n "_PHASE", "周期任务" #n "是否等待启动/恢复后的第一个新边沿。"}, \
    {"C_PR" #n "_PERIOD", "周期任务" #n "周期拍数的低16位。"}, \
    {"C_PR" #n "_PERIOD_HI", "周期任务" #n "周期拍数的高16位。"}, \
    {"C_PR" #n "_LEFT", "周期任务" #n "本周期剩余拍数的低16位。"}, \
    {"C_PR" #n "_LEFT_HI", "周期任务" #n "本周期剩余拍数的高16位。"}, \
    {"C_PR" #n "_SKIP", "周期任务" #n "启动/恢复前应排除的积压拍数。"}, \
    {"C_PR" #n "_PENDING", "周期任务" #n "已到期、等待主循环逐次分派的事件数。"}

static const TeachingSymbol teaching_generated_symbols[] = {
    /* comboschedule.c and comboactions.c */
    {"C_BOOT_FLAG", "启动事件的一次性标志，避免每轮主循环重复执行上电规则。"},
    {"C_PIT_FIRST", "主时基首次同步标志，用读回OUT0和重新装载排除启动旧边沿。"},
    {"C_PITQ", "主循环尚未消化的硬件时基事件队列，单位为拍。"},
    {"C_KK1Q", "已经从8259收集、等待逐个处理的KK1单脉冲事件数。"},
    {"C_KK2Q", "已经从8259收集、等待逐个处理的KK2单脉冲事件数。"},
    {"C_SW", "本轮读到的拨码开关字节。"},
    {"C_SW_SEEN", "是否已经取得开关初始快照；初次读取不当作变化事件。"},
    {"C_SW_DIFF", "前后两次开关值异或得到的变化位掩码。"},
    {"C_KEY", "最近一次接收的0～F键码；启动值FFH表示尚无有效键。"},
    {"C_VALUE", "组合规则共用的16位当前值，可由输入、变量或动作更新。"},
    {"C_VALUE_PREV", "共用当前值的旧快照，用来触发数值变化事件。"},
    {"C_FLAG", "供组合条件和动作使用的0/1标志。"},
    {"C_TFIRST", "主计时器的设定起点，单位为秒。"},
    {"C_TLAST", "主计时器的设定终点，单位为秒。"},
    {"C_TVAL", "主计时器的当前秒数，每次向终点前进一步。"},
    {"C_TSTATE", "主计时器状态：0待机、1运行、2暂停、3结束。"},
    {"C_TDONE", "主计时器刚到终点时锁存的完成事件，分派后清除。"},
    {"C_TIMER_EPOCH", "主计时器启动/重置代次，用来识别相对周期的计时起点变化。"},
    {"C_TIMER_PHASE", "主计时器恢复相位代次，用来排除恢复前积压的周期事件。"},
    {"C_RUN_EPOCH", "运行期间周期调度记录的主计时器启动代次快照。"},
    {"C_RUN_PHASE", "运行期间周期调度记录的恢复相位快照。"},
    {"C_RUN_SKIP", "运行期间周期规则需要跳过的旧主时基拍数。"},
    {"C_BLINK", "整屏显示的熄灭标志，按规则触发亮/灭或翻转。"},
    {"C_FROZEN", "显示内容更新冻结标志；数码管扫描仍会继续。"},
    {"C_LED", "最近输出到LED的逻辑字节，后续移位和位操作以此为基础。"},
    {"C_ZONE_HIDDEN", "分区熄灭掩码，位0～5分别对应X1～X6。"},
    {"C_ZONE_FROZEN", "禁止后续动作改写的数码管分区掩码。"},
    {"C_ZONE_SAVED", "分区冻结/扫描辅助使用的六字节段码快照。"},
    {"C_ZONE_HELD", "保持当前可见画面的分区掩码，实时DIGITS仍可更新。"},
    {"C_ZONE_LATCH", "保持显示动作捕获的六位可见段码。"},
    {"C_STEP_TIMER", "主计时器朝终点加一或减一，到达终点时登记一次完成事件。"},
    {"C_TOGGLE_PAUSE", "主计时器运行/暂停切换，恢复时更新计时相位。"},
    {"C_STOP_TIMER", "停止正在运行或暂停的主计时器，按AL决定是否登记完成事件。"},
    {"C_SHOW_FIXED", "从SI指向的六字节数字表更新显示，FFH编码为空白。"},
    {"C_SHOW_DECIMAL", "把AX按五位十进制写入显示缓冲区。"},
    {"C_SHOW_DECIMAL_AT", "将AX的十进制数字写入指定区域，SI为末位地址，CX为位数。"},
    {"C_SHOW_VAR_HEX_AT", "把变量值按十六进制写入指定数码管区域。"},
    {"C_ZONE_HOLD_REFRESH", "按熄灭、保持快照、实时内容的优先级逐位扫描数码管。"},
    {"C_PIT_COLLECTED", "本轮主时基中断收集结束，进入后续设备和事件处理。"},
    {"C_KEY_DONE", "本轮按键事件检查结束的汇合点。"},

    TEACH_GEN_VAR(1), TEACH_GEN_VAR(2), TEACH_GEN_VAR(3), TEACH_GEN_VAR(4),
    TEACH_GEN_VAR(5), TEACH_GEN_VAR(6), TEACH_GEN_VAR(7), TEACH_GEN_VAR(8),
    {"C_VAR_EVENT", "当前变量变化事件对应的变量槽号1～8。"},
    TEACH_GEN_CLOCK(2), TEACH_GEN_CLOCK(3),
    {"C_CLOCK_RELOAD", "辅助计时器每增减一秒所需的主时基拍数。"},
    {"C_CLOCK_PENDING", "辅助计时器完成事件位图，分别登记计时器2和3。"},
    {"C_CLOCK_EVENT", "本次辅助计时器完成事件对应的计时器编号。"},
    TEACH_GEN_DELAY(1), TEACH_GEN_DELAY(2), TEACH_GEN_DELAY(3), TEACH_GEN_DELAY(4),
    {"C_DELAY_PENDING", "四个单次延时槽的到时事件位图。"},
    {"C_DELAY_EVENT", "当前正在分派到时事件的延时槽编号。"},
    TEACH_GEN_PERIODIC(1), TEACH_GEN_PERIODIC(2), TEACH_GEN_PERIODIC(3), TEACH_GEN_PERIODIC(4),
    {"C_PR_EVENT", "当前周期任务事件对应的槽号1～4。"},
    {"C_PR_ARM", "由DX:AX周期拍数启动BX指向的周期任务，并排除旧拍。"},
    {"C_PR_PAUSE", "暂停BX指向的周期任务，保留剩余完整周期长度。"},
    {"C_PR_RESUME", "恢复BX指向的周期任务，从新边沿继续计时。"},
    {"C_PR_CANCEL", "停止BX指向的周期任务并清除未分派事件。"},

    /* combodevices.c, comboadctime.c and ADC statistics helpers */
    {"C_ADC_VALUE", "最近一次有效ADC采样码，范围0～255。"},
    {"C_ADC_VALID", "是否已有可供显示、比较或输出的有效ADC样本。"},
    {"C_ADC_DONE", "ADC本次完成事件锁存，事件分派后清除。"},
    {"C_ADC_BUSY", "ADC转换状态，0表示没有正在等待的转换。"},
    {"C_ADC_TIMEOUT", "最近一次ADC请求是否超时。"},
    {"C_ADC_TIMEOUT_EVENT", "等待分派的ADC超时事件。"},
    {"C_ADC_BATCHES", "延时采样模式为排除启动前旧拍并等足转换时间所需的批次数。"},
    {"C_ADC_LEFT", "延时采样还需等待的主时基批次数。"},
    {"C_ADC_POLL_LIMIT", "未启用硬件超时节拍时，ADC状态轮询的最大次数。"},
    {"C_ADC_POLLS", "ADC当前轮询等待计数，用于判定超时。"},
    {"C_ADC_BEGIN", "空闲时启动ADC请求，并初始化本次转换的等待状态。"},
    {"C_ADC_CANCEL", "取消当前ADC请求，并处理旧EOC可能留下的等待状态。"},
    {"C_ADC_POLL_STEP", "主循环推进一次ADC查询/等待，不在此长期阻塞显示刷新。"},
    {"C_ADC_IRQ", "处理已收集的EOC完成事件，确认当前请求后读取结果。"},
    {"C_ADC_FINISH", "读取新ADC结果，更新有效值并登记完成事件。"},
    {"C_ADC_TIME_START_LO", "ADC硬件超时起始拍数的低16位。"},
    {"C_ADC_TIME_START_HI", "ADC硬件超时起始拍数的高16位。"},
    {"C_ADC_TIME_LEFT_LO", "ADC超时倒计数的低16位。"},
    {"C_ADC_TIME_LEFT_HI", "ADC超时倒计数的高16位。"},
    {"C_ADC_TIME_SKIP", "ADC超时计时需要先跳过的旧时基拍数。"},
    {"C_ADC_TIME_PERIOD", "标记当前是否正在周期规则回调中，辅助超时计时对齐。"},
    {"C_ADC_TIME_DUE", "ADC硬件等待期限已到，等待主循环执行超时处理。"},
    {"C_ADC_TIME_HOLD", "旧转换完成信号尚未排除时的隔离状态，防止旧EOC冒充新样本。"},
    {"C_ADC_BATCH_TARGET", "正在收集的ADC统计批次目标样本数，0表示未开启批次。"},
    {"C_ADC_BATCH_REPEAT", "ADC统计批次是否在完成后继续下一组。"},
    {"C_ADC_BATCH_PENDING", "本组ADC统计已完成、等待分派的事件。"},
    {"C_ADC_BATCH_READY", "是否存在可读取的最近一组完整统计结果。"},
    {"C_ADC_BATCH_WORK_COUNT", "当前尚未完成批次已收集的样本数。"},
    {"C_ADC_BATCH_WORK_SUM", "当前尚未完成批次的采样码总和。"},
    {"C_ADC_BATCH_WORK_MIN", "当前批次已收集样本的最小值。"},
    {"C_ADC_BATCH_WORK_MAX", "当前批次已收集样本的最大值。"},
    {"C_ADC_BATCH_MEAN", "最近一组完整ADC批次的整数均值。"},
    {"C_ADC_BATCH_MIN", "最近一组完整ADC批次的最小采样码。"},
    {"C_ADC_BATCH_MAX", "最近一组完整ADC批次的最大采样码。"},
    {"C_ADC_BATCH_SUM", "最近一组完整ADC批次的采样码总和。"},
    {"C_ADC_BATCH_COUNT", "最近一组完整ADC批次的样本总数。"},
    {"C_ADC_BATCH_BINDING", "当前ADC批次绑定的阈值会话位，未绑定时为0。"},
    {"C_ADC_BATCH_INFLIGHT", "启动本次转换时锁存的批次会话资格，完成时据此判断是否计入。"},
    {"C_ADC_BAND_PENDING", "已确认的ADC阈值上穿/下穿事件位图。"},
    {"C_ADC_BAND_ACTIVE", "已开启的ADC阈值会话位图。"},
    {"C_ADC_BAND_ELIGIBLE", "当前转换启动时有效的阈值会话位图。"},
    {"C_ADC_BAND_CURRENT", "当前正在分派的阈值上穿/下穿事件位图。"},

    /* combodacplay.c and the scheduler's timed output phase guard */
    {"C_DAC_WAVE", "所选DAC波形编号：0锯齿、1方波、2三角、3阶梯。"},
    {"C_DAC_PLAY_LENGTH", "自定义DAC样点表的样点数量。"},
    {"C_DAC_PLAY_BYTES", "按所配置顺序存放的DAC数字样点表。"},
    {"C_DAC_PLAY_CYCLES", "自定义DAC样点表尚需播放的轮数。"},
    {"C_DAC_PLAY_STOP_WORD", "DAC播放结束后的输出码；FFFFH表示保持最后输出。"},
    {"C_DAC_PLAY_POS", "DAC当前轮已推进的样点位置，反向播放时再换算表下标。"},
    {"C_DAC_PLAY_ON", "自定义DAC样点表播放是否已经启动。"},
    {"C_DAC_PLAY_REVERSE", "DAC样点表是否按反方向读取。"},
    {"C_DAC_PLAY_PAUSED", "DAC播放暂停标志，暂停时保持模拟输出。"},
    {"C_DAC_PLAY_DONE", "DAC样点表完整播放结束的待分派事件。"},
    {"C_DAC_TICK_SKIP", "DAC启动/恢复前积压的时基拍数，先跳过再推进样点。"},
    {"C_DAC_TICK_OPEN", "本轮时基是否允许推进DAC播放样点。"},
    {"C_DAC_TICK_HEAD", "当前位于主周期规则的回调头部，用于修正DAC旧拍快照。"},
    {"C_DAC_DWELL_STATE", "DAC恢复后的完整保持时间相位，先等待新边沿再累计。"},
    {"C_DAC_PLAY_STEP", "输出一个自定义DAC样点并推进位置，最后一点保持完后再登记结束。"},
    {"C_DAC_CLOCK_ARM", "为DAC新播放记录并排除启动前的积压时基事件。"},
    {"C_DAC_CLOCK_RESUME", "恢复DAC播放并重建当前样点的完整保持间隔。"},

    /* combodevices.c and SRAM record cursor/validity generators */
    {"C_SRAM_BASE", "SRAM任务的起始字节偏移，段地址由SRAM_SEG给出。"},
    {"C_SRAM_WORDS", "SRAM校验或记录区域的字数，每字占两字节。"},
    {"C_SRAM_RESULT", "SRAM校验结果：0未完成、1通过、2失败。"},
    {"C_SRAM_DONE", "SRAM任务刚结束的待分派事件。"},
    {"C_SRAM_PHASE", "SRAM分步校验阶段：0空闲、1写测试字、2读回比较。"},
    {"C_SRAM_PATTERN", "SRAM本次校验采用的数据规律编号。"},
    {"C_SRAM_INDEX", "SRAM分步校验当前处理的字序号。"},
    {"C_SRAM_FAIL", "首个SRAM校验失败的字节偏移，FFFFH表示尚未发现失败。"},
    {"C_SRAM_EXPECT", "SRAM首个失败位置应当读到的数据字。"},
    {"C_SRAM_ACTUAL", "SRAM首个失败位置实际读回的数据字。"},
    {"C_SRAM_LOG_INDEX", "ADC采样写入SRAM环形记录区的当前字序号。"},
    {"C_SRAM_LOG_PENDING", "SRAM校验忙时暂存了一个待写入的ADC记录。"},
    {"C_SRAM_LOG_VALUE", "SRAM忙时暂存、之后再提交的ADC采样码。"},
    {"C_SRAM_POLL_STEP", "每轮主循环只推进一个SRAM校验步骤，保留扫描和按键响应。"},
    {"C_SRAM_LOG_ADC", "把当前有效ADC采样值写入SRAM记录区，忙时可延后提交。"},
    {"C_SR_READ_BYTE", "从SI指定的SRAM字节位置读入AL并清零AH，内部设置并恢复ES。"},
    {"C_SR_WRITE_BYTE", "把AL写入指定SRAM字节位置，保存并恢复ES。"},

    /* combogestureasm.c: key gesture state */
    {"C_G_KEY", "正在确认短按、长按或连发的键码，FFH表示无键。"},
    {"C_G_RAW", "本轮扫描得到的原始手势键值。"},
    {"C_G_FLAGS", "该键配置的短按、长按、连发事件类型位图。"},
    {"C_G_BLOCKED", "检测到多键或未松开就换键，等待全部松开后重新接收。"},
    {"C_G_MATCHED", "本轮稳定扫描值是否仍与正在计时的键一致。"},
    {"C_G_PHASE", "手势计时是否还需先用新边沿建立完整计时相位。"},
    {"C_G_QUALIFIED", "本次按住已达到长按确认条件，松开时不再补短按。"},
    {"C_G_SHORT_KEY", "已经锁存、等待分派的短按键码。"},
    {"C_G_LONG_KEY", "已经锁存、等待分派的长按键码。"},
    {"C_G_LEFT", "距离长按或下一次连发所剩的硬件时基拍数。"},
    {"C_G_SKIP", "按键开始计时前积压的旧拍，不计入本次按住时间。"},
    {"C_G_GAP", "长按后两次连发之间的间隔拍数。"},
    {"C_G_REPEATS", "已产生、等待逐个分派的连发事件数。"},
    {"C_G_EVENT_TABLE", "按0～F索引的手势事件类型配置表。"},
    {"C_G_HOLD_TABLE", "按0～F索引的长按确认拍数表。"},
    {"C_G_GAP_TABLE", "按0～F索引的连发间隔拍数表。"},
    {"C_EXT_ARMED", "外部CLK0单脉冲计数任务是否已经装载启动。"},
    {"C_EXT_DONE", "外部脉冲计数达到初值的完成事件。"},

    /* part_io*.inc */
    {"PART_SWITCH_VALUE", "按所选位掩码及高/低有效设置处理后的稳定开关值。"},
    {"PART_SWITCH_CHANGED", "本轮是否确认了一次符合配置的开关变化。"},
    {"PART_SWITCH_PREV", "上一轮的开关值快照，用于变化检测。"},
    {"PART_SWITCH_CANDIDATE", "正在等待连续多轮确认的候选开关值。"},
    {"PART_SWITCH_STABLE", "候选开关值连续稳定的主循环轮数。"},
    {"PART_SWITCH_ACTION_VALUE", "开关动作映射使用的稳定逻辑值。"},
    {"PART_SWITCH_ACTION_RISE", "本轮由低变高的开关位掩码。"},
    {"PART_SWITCH_ACTION_FALL", "本轮由高变低的开关位掩码。"},
    {"PART_KK1_EVENTS", "本轮主循环接收并经分频处理后的KK1动作事件数。"},
    {"PART_KK2_EVENTS", "本轮主循环接收并经分频处理后的KK2动作事件数。"},
    {"PART_KK1_RAW_EVENTS", "KK1分频前的原始脉冲事件数。"},
    {"PART_KK1_REMAINDER", "KK1按每N次触发时保留到下一轮的脉冲余数。"},
    {"PART_KK2_REMAINDER", "KK2按每N次触发时保留到下一轮的脉冲余数。"},
    {"PART_LED_VALUE", "LED当前逻辑输出字节。"},
    {"PART_LED_TABLE", "配置生成的LED输出图案表。"},
    {"PART_LED_SEQUENCE_INDEX", "自定义LED序列当前图案的下标。"},
    {"PART_LED_SEQUENCE_DIRECTION", "自定义LED序列当前前进或返回的方向。"},
    {"PART_LED_SEQUENCE_PAUSED", "自定义LED序列暂停标志。"},
    {"PART_LED_SEQUENCE_DONE", "自定义LED序列已经到达所配置终点。"},
    {"PART_LED_SEQUENCE_HOLD", "当前LED图案尚需保持的步数。"},

    /* part_display.c and part_seg_custom.inc */
    {"PART_SEG_CONTENT", "数码管配置生成的固定显示内容表。"},
    {"PART_SEG_FRAME_COUNT", "以扫描帧作为移动时钟时，距离下次移动的剩余帧数。"},
    {"PART_SEG_WALK_POS", "逐位移动显示当前所在的位置下标。"},
    {"PART_SEG_WALK_VALUE", "逐位移动显示当前使用的数字。"},
    {"PART_SEG_OFFSET", "整组显示内容当前的平移偏移。"},
    {"PART_SEG_RIGHT", "往返移动显示当前采用的方向标志。"},
    {"PART_SEG_FRAME_INDEX", "自定义数码管帧表当前选中的帧号。"},
    {"PART_SEG_CUSTOM_PAUSED", "自定义数码管帧播放是否暂停。"},
    {"PART_SEG_CUSTOM_DIRECTION", "自定义帧表播放方向，0前进、1返回。"},
    {"PART_SEG_CUSTOM_REMAIN", "当前自定义显示帧尚需保持的计数。"},
    {"PART_KEY_EVENT", "本轮确认的新按键事件，FFH表示本轮没有新事件。"},
    {"PART_KEY_VALUE", "按键动作维护的用户字节值，可按配置加减、清零或翻转。"},
    {"PART_KEY_RAW", "当前矩阵扫描得到的原始键码。"},
    {"PART_KEY_STABLE", "已确认的稳定按键状态，用于抑制长按重复。"},
    {"PART_KEY_FRAMES", "原始键值连续稳定的扫描帧数。"},
    {"PART_KEY_HOLD", "当前按住或连发动作使用的剩余计数。"},
    {"PART_KEY_PENDING", "等待交给按键动作处理的键码。"},
    {"PART_KEY_SEG_POS", "按键往返显示当前使用的位置，0对应X1、5对应X6。"},
    {"PART_KEY_SEG_DIR", "按键往返显示的方向，0朝X1、1朝X6。"},
    {"PART_KEY_SKIP_DEFAULT", "自定义键映射要求跳过原有默认动作的标志。"},
    {"PART_KEY_TRIGGERS", "按0～F保存各键触发方式的配置表。"},
    {"PART_KEY_BEHAVIORS", "按0～F保存自定义动作与默认动作关系的配置表。"},
    {"PART_KEY_HOLD_TABLE", "按0～F索引的按住确认阈值表。"},
    {"PART_KEY_REPEAT_TABLE", "按0～F索引的重复触发间隔表。"},
    {"PART_KEY_SERVICE", "扫描并确认按键状态，生成本轮按键事件。"},
    {"PART_KEY_BIND_DISPATCH", "按当前键码分派配置的自定义按键动作。"},
    {"PART_KEY_BIND_DONE", "按键自定义映射分派完毕后的恢复与返回位置。"},
    {"PART_KEY_DISPLAY", "按配置执行按键左移显示或单数字往返显示。"},

    /* part_time.c, part_time_period.inc and parts.c */
    {"PART_PIT_RUNNING", "8254当前计时/计数任务的运行标志。"},
    {"PART_PIT_LAST", "上一次观察到的OUT状态，用于边沿检测。"},
    {"PART_PIT_EVENTS", "本轮主循环得到的8254到时或周期事件数。"},
    {"PART_PIT_TOTAL", "累计的8254事件数，16位计数溢出后回绕。"},
    {"PART_PIT_INDEX", "多周期配置中当前选中的周期表下标。"},
    {"PART_PIT_PERIODS", "多周期配置生成的8254计数初值表。"},
    {"PART_IRQ6_COUNT", "IR6示例服务程序累计登记的中断次数。"},
    {"PART_IRQ7_COUNT", "IR7示例服务程序累计登记的中断次数。"},
    {"PART_IRQ7_ACTIVE", "IR7延时显示示例当前正在服务的状态标志。"},
    {"PART_IRQ_LED_STATE", "实验三中断流水灯示例当前点亮的位图。"},
    {"PART_W10_STATE", "实验十状态：0录入、1运行、2暂停、3闪亮、4闪灭、5已退出。"},
    {"PART_W10_MINUTES", "实验十通过数字键录入的分钟初值。"},
    {"PART_W10_DIGITS", "实验十当前已经录入的分钟数字位数。"},
    {"PART_W10_SECONDS", "实验十当前剩余的总秒数。"},
    {"PART_W10_TICKS", "本轮收集、等待按键优先处理后再消化的秒拍数。"},
    {"PART_W10_FLASH", "实验十到时闪烁使用的剩余次数计数。"},
    {"PART_W10_SERVICE", "实验十主服务入口，先处理按键，再消化秒拍并刷新显示。"},
    {"PART_TICK_SERVICE", "公共8254节拍调度入口，将事件分配给各个定时动作。"},
    {"PART_TICK_RUN", "消化一个公共时基事件，逐项推进定时动作的分频计数。"},
    {"PART_TICK_RETURN", "本轮公共时基事件全部处理完毕后的返回位置。"},

    /* part_analog.c, part_dac_dwell.inc and part_sram_custom.inc */
    {"PART_ADC_VALUE", "ADC部件最近发布的结果，多点模式下为完整一组的平均值。"},
    {"PART_ADC_NEW", "本轮ADC服务是否发布了一个新结果。"},
    {"PART_ADC_PENDING", "等待启动的ADC请求标志，重复请求会合并。"},
    {"PART_ADC_STATE", "ADC部件转换状态，0空闲、1等待EOC中断完成。"},
    {"PART_ADC_ERROR", "ADC查询或等待EOC超时的错误标志。"},
    {"PART_ADC_BATCH_LEFT", "本次多点平均还需完成的ADC转换次数。"},
    {"PART_ADC_BATCH_SUM", "本次多点平均已经采得的采样码总和。"},
    {"PART_ADC_RAW", "多点平均模式最近一次未经平均的单点采样码。"},
    {"PART_ADC_IRQ_LEFT", "中断采样等待EOC的剩余主循环轮数。"},
    {"PART_ADC_REQUEST", "登记一次ADC采样请求，由后续服务推进转换。"},
    {"PART_ADC_PUMP", "推进ADC请求、等待完成并发布新结果。"},
    {"PART_ADC_POLL_LOW", "启动后立即查询EOC低电平，确认转换已经进入忙状态。"},
    {"PART_ADC_POLL_HIGH", "查询EOC高电平，确认本次转换结束。"},
    {"PART_ADC_READ_NEW", "读取完成结果并累加或发布ADC新样本。"},
    {"PART_DAC_KIND", "当前选择的DAC基本波形编号。"},
    {"PART_DAC_HOLDS", "锯齿、方波、三角、阶梯各自的样点保持循环次数表。"},
    {"PART_DAC_INDEX", "DAC样点表当前输出位置。"},
    {"PART_DAC_TABLE", "按所配置波形或自定义内容生成的DAC样点表。"},
    {"PART_DAC_GROUP", "多组DAC样点配置中当前所在的组。"},
    {"PART_DAC_FIRST", "当前DAC分组的首样点下标。"},
    {"PART_DAC_LIMIT", "当前DAC分组在样点表中的结束下标，不包含该下标。"},
    {"PART_DAC_LEFT", "DAC分组播放当前样点尚需保持的计数。"},
    {"PART_DAC_PAUSED", "DAC分组播放暂停标志。"},
    {"PART_DAC_FINISHED", "DAC分组播放已经完成的状态标志。"},
    {"PART_DAC_STEP", "按所选波形或样点表输出一个点，并推进样点位置。"},
    {"PART_SRAM_BUFFER", "批量SRAM读写在程序数据段中使用的字缓冲区。"},
    {"PART_SRAM_VALUE", "SRAM当前数据字；校验模式也用于保存首个失败位置的实际值。"},
    {"PART_SRAM_PASS", "SRAM校验通过标志。"},
    {"PART_SRAM_FAILED_OFFSET", "首个校验失败的SRAM字节偏移，FFFFH表示尚无失败。"},
    {"PART_SRAM_EXPECTED", "SRAM校验失败位置的预期数据字。"},
    {"PART_SRAM_NEXT", "SRAM顺序/环形记录下一次写入的字序号，访问时再乘2形成字节偏移。"},
    {"PART_SRAM_COUNT", "SRAM记录区已经保存的有效记录数。"},
    {"PART_SRAM_FULL", "SRAM记录区已满的状态标志。"},
    {"PART_SRAM_DONE_PENDING", "等待发布的SRAM完成事件。"},
    {"PART_SRAM_FAILED_PENDING", "等待发布的SRAM失败事件。"},
    {"PART_SRAM_DONE_NEW", "本轮主循环发布的SRAM完成事件。"},
    {"PART_SRAM_FAILED_NEW", "本轮主循环发布的SRAM失败事件。"},
    {"PART_SRAM_SWITCH_DONE", "开关触发SRAM操作时的已处理标志，防止保持同一开关状态反复执行。"},
    {"PART_SRAM_STORE", "向所配置的SRAM位置或记录区写入AX数据字。"},
    {"PART_SRAM_LOAD", "从所配置的固定SRAM位置读回数据字到AX。"},
    {"PART_SRAM_READ_RECORD", "按BX所给的记录序号读入AX，CF置位表示越界。"},
    {"PART_SRAM_RUN", "执行当前选择的SRAM单次、批量或校验任务。"},
    {"PART_TDX_DIGITS", "输出区十进制数字转换用的字符缓冲区。"},
    {"PART_TDX_STARTUP", "TDX输出部件尚未执行首次输出的标志。"},
    {0, 0}
};

/* Numbered labels and fields whose generated prefix has one verified role.
 * Longer names precede shorter overlapping ones for first-match runtimes.
 */
static const TeachingSymbol teaching_generated_prefixes[] = {
    {"C_ADC_BAND_MEAN_CUR_", "当前阈值确认事件携带的连续样本均值快照。"},
    {"C_ADC_BAND_CANDIDATE_", "该阈值监视器正在连续确认的候选高/低侧。"},
    {"C_ADC_BAND_COUNT_", "该阈值监视器连续落在候选侧的有效采样次数。"},
    {"C_ADC_BAND_SIDE_", "该阈值监视器已经确认的高/低侧状态。"},
    {"C_ADC_BAND_SUM_", "该阈值监视器当前连续确认样本的采样码总和。"},
    {"C_ADC_BAND_MEAN_", "该阈值监视器最近确认的一组连续样本的均值。"},
    {"C_SRV_COUNT_", "指定SRAM记录区已经标记为有效的记录数量。"},
    {"C_SRV_BITS_", "指定SRAM记录区的有效位图，每位对应一条记录。"},
    {"C_SRV_FIRST_", "指定SRAM记录区第一条有效记录的索引。"},
    {"C_SRV_NEXT_", "指定SRAM记录区下一次查找有效记录的起始索引。"},
    {"C_SR_R", "指定SRAM记录区的顺序读取游标，保存字节偏移。"},
    {"C_SR_W", "指定SRAM记录区的顺序写入游标，保存字节偏移。"},
    {"C_PERIOD_", "该条周期规则距离触发动作所剩的主时基拍数，到零后重装。"},
    {"C_TEXT_", "该条规则生成的固定数字内容表，FFH表示空白。"},
    {"C_WINDOW_", "该条显示窗口动作生成的起点和宽度表。"},
    {"C_EVENT_", "按事件编号分派组合规则的子程序入口。"},
    {"C_RULE_", "指定编号组合规则的条件/动作入口。"},
    {"C_SKIP_", "当前规则或条件组跳过后汇合的出口标签。"},
    {"C_ACT_END_", "显示或输出动作的保护条件不满足时跳到的动作出口。"},
    {"C_BRANCH_BODY_", "互斥条件分支满足后开始执行动作的位置。"},
    {"C_BRANCH_FAIL_", "当前互斥分支未满足，继续检查下一个分支的位置。"},
    {"C_GROUP_BODY_", "事件条件组满足后顺序执行组内动作的位置。"},
    {"C_GROUP_ELSE_", "条件组转入否则分支的位置。"},
    {"C_GROUP_SKIP_", "当前条件组不满足时跳过该组动作的位置。"},
    {"C_GUARD_OK_", "组合条件求值通过后的汇合标签。"},
    {"C_QUEUE_DONE_", "当前事件队列没有待处理项时的出口。"},
    {"C_NOT_DONE_", "当前一次性完成事件尚未发生或已消费后的出口。"},
    {"C_VAR_ACTION_END_", "当前变量动作被跳过或已完成后的出口标签。"},
    {"C_VAR_UNCHANGED_", "该变量与快照相同，跳过变化事件的位置。"},
    {"C_VAR_DAC_READY_", "变量值已限制在DAC的0～255范围内，可以输出。"},
    {"C_USER_", "用户手写子程序钩子的编号入口，具体功能由用户代码定义。"},
    {"C_PR_O_", "周期任务状态结构中指定字段的字节偏移常量。"},
    {"PART_RULE_END_", "自定义部件规则执行完毕或条件不满足后的返回出口。"},
    {"PART_RULE_RUN_", "自定义部件规则条件满足后执行动作的位置。"},
    {"PART_RULE_OK_", "自定义部件规则某个条件测试通过后的继续位置。"},
    {"PART_RULE_", "自定义部件规则的编号子程序入口。"},
    {"PART_CUSTOM_SKIP_", "跳过内嵌自定义子程序正文，避免主流程顺序误入。"},
    {"PART_LINK_DONE_", "部件联动条件未满足或动作完成后的返回出口。"},
    {"PART_LINK_ACT_", "按本轮事件次数重复执行联动动作的循环位置。"},
    {"PART_LINK_", "从输入事件转发到所配置输出动作的部件联动子程序。"},
    {"PART_KEY_BIND_OTHER_", "当前键不匹配此映射，继续比较下一个键。"},
    {"PART_KEY_BIND_", "指定0～F键码的自定义动作子程序。"},
    {"PART_SWITCH_ACTION_COUNT", "指定拨码边沿映射已经累计的触发次数。"},
    {"PART_TICK_NEXT_", "公共节拍调度继续检查下一个分频动作的位置。"},
    {"PART_TICK_", "公共时基分配给某个定时动作的剩余分频拍数。"},
    {"PART_PIT_RELOAD", "按所配置通道、工作方式和初值重新装载8254。"},
    {"PART_PIT_READ", "读回所配置8254通道的当前状态或OUT位。"},
    {0, 0}
};

#undef TEACH_GEN_VAR
#undef TEACH_GEN_CLOCK
#undef TEACH_GEN_DELAY
#undef TEACH_GEN_PERIODIC

#endif
