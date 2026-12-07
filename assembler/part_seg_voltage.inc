/* Reading is the most recently completed sample from the selected ADC mode. */
static void emit_segment_voltage(PartOutput *out, int start, int reference)
{
    parts_put(out, PART_PROC,
        "; ADC 码 0 与 255 分别对应 0 和所设参考电压。\n"
        "    XOR AX,AX\n"
        "    MOV AL,PART_ADC_VALUE\n"
        "    MOV BX,%d\n"
        "    MUL BX ; DX:AX = ADC 码 × 参考电压（0.01 V）\n"
        "    ADD AX,127\n"
        "    ADC DX,0\n"
        "    MOV BX,255\n"
        "    DIV BX ; 四舍五入后 AX 为电压（0.01 V）\n", reference);
    emit_numeric_region(out, start, 3, 10, 0);
    parts_put(out, PART_PROC,
        "    OR DIGITS+%d,80H ; 第一位打开小数点，显示 X.XX\n", start);
    parts_put(out, PART_WIRE,
        "按 0～255 对应 0～%d.%02d V 的端点近似换算，连续三位显示两位小数。"
        "ADC 尚无有效样本时显示 0.00，采样失败保留上一次结果。参考值应按实际参考电压或题目填写。\n",
        reference / 100, reference % 100);
}
