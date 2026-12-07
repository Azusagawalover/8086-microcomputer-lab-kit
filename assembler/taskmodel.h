#ifndef ASM_TASK_MODEL_H
#define ASM_TASK_MODEL_H

#include "project.h"

enum TaskInput {
    TASK_INPUT_KEY, TASK_INPUT_TICKS, TASK_INPUT_ADC, TASK_INPUT_SWITCH, TASK_INPUT_KK
};
enum TaskPhase {
    TASK_PHASE_IDLE, TASK_PHASE_RUNNING, TASK_PHASE_PAUSED, TASK_PHASE_DONE
};

#define TASK_MODEL_HISTORY 24
#define TASK_MODEL_LOG_CAP 160
#define TASK_MODEL_MAX_TICKS 1000u

typedef struct {
    TaskSpec spec;
    int ready, phase;
    unsigned base_ms, reload, period_ticks, flash_ticks;
    unsigned value, age, flash_age, position, sample, input, wave;
    unsigned wave_position[4];
    int blank, flash_dark, sample_valid, adc_busy, adc_requested;
    unsigned long event_count;
    unsigned log_next, log_size;
    char log[TASK_MODEL_HISTORY][TASK_MODEL_LOG_CAP];
} TaskModel;

/* Rule-level model. KEY accepts 0..F, ADC/SWITCH accept 0..255,
 * TICKS/KK accept 1..1000. Return NULL on success or a UTF-8 error. */
const char *task_model_init(TaskModel *model, const TaskSpec *spec);
const char *task_model_input(TaskModel *model, int action, unsigned value);

/* UTF-8 with LF line breaks. Capacity includes the terminating NUL. */
const char *task_model_report(const TaskModel *model, char *out, size_t cap);
const char *task_accept(const TaskSpec *spec, const Project *project, char *out, size_t cap);

#endif
