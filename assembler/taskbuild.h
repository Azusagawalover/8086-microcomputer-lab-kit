#ifndef ASM_TASK_BUILD_H
#define ASM_TASK_BUILD_H

#include "project.h"
#include "task_rules.h"

typedef struct {
    char *text;
    size_t capacity;
    size_t length;
    int ok;
} TaskWriter;

void task_writer_init(TaskWriter *writer, char *buffer, size_t capacity);
void task_write(TaskWriter *writer, const char *format, ...);

const char *task_name(int kind);
/* Requested base tick in ms and the corresponding effective count, 2..65536.
 * Both outputs are 0 when the task requires no timer. Encode 65536 as 0000H.
 */
const char *task_tick(const TaskSpec *spec, unsigned *ms, unsigned *reload);
const char *task_validate(const TaskSpec *spec);
void task_config(const Project *project, AsmConfig *config);

/* These functions are called after validating fields and configuring hardware.
 * Fill UTF-8 MAIN/DATA/INIT in code[0/1/2]. LF input is accepted.
 */
const char *task_timer(const TaskSpec *spec, Project *out);
const char *task_digital(const TaskSpec *spec, Project *out);
const char *task_analog(const TaskSpec *spec, Project *out);

/* Build a new project. On error the caller's project is untouched. */
const char *task_build(const TaskSpec *spec, Project *out);

#endif
