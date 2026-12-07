#ifndef MICROASM_COMBO_ROUTES_H
#define MICROASM_COMBO_ROUTES_H

#include "combo.h"
#include "comboparse.h"

#define COMBO_ROUTE_CHOICES 4
#define COMBO_ROUTE_CHANGE_LIMIT 9
#define COMBO_ROUTE_ADC(mode) (1u << (mode))

typedef struct {
    unsigned locked_io;         /* Keep selected IOYs: 8255, 8254, ADC and DAC. */
    unsigned locked_mir;        /* Keep effective routes: OUT0, EOC, KK1 and KK2. */
    unsigned adc_modes;         /* Allowed ADC methods, or 0 to keep the selected method. */
    const Project *connected;   /* Optional reference for existing connections. */
} ComboRouteOptions;

typedef struct {
    int io[4], route[4], adc_mode;   /* Candidate settings. Inactive MIR routes are zero. */
    ComboPlan plan;
    unsigned io_changed, mir_changed;
    unsigned route_edits;           /* Estimated removals and additions for CS, CLK0, MIR and EOC→PA7. */
    int adc_changed;                /* Compared with the supplied draft. */
} ComboRouteCandidate;

typedef struct {
    unsigned count;
    ComboRouteCandidate candidate[COMBO_ROUTE_CHOICES];
    char issue[768];
    ComboPlanIssue origin;
    int strict;
} ComboRouteSet;

typedef struct { int kind, before, after; } ComboRouteChange;

typedef struct {
    ComboSpec spec;
    char error[768];
} ComboRouteRetention;

/* Apply only the locks to a complete traced extraction. A locked automatic
 * MIR uses the effective route of the current draft. On error, spec is
 * untouched and the reason is returned in error. */
const char *combo_routes_retain_locked(const ComboSpec *current, const ComboSpec *parsed,
                                       const ComboParseTrace *trace, const ComboRouteOptions *options,
                                       ComboRouteRetention *out);

/* Search the combinations supported by combo_plan. Only adc_modes permits a
 * different ADC wait method. A locked automatic MIR uses the reference
 * connection, or the effective route of a valid draft when no reference is
 * available. A physical connection included in a lock is kept in the result.
 * Choices are ranked by estimated rewiring, ADC method and draft preferences.
 * A NULL return means at least one choice. Errors are returned in issue when
 * possible. The draft and connected project are read-only throughout.
 */
const char *combo_routes_find(const ComboSpec *spec, const ComboRouteOptions *options,
                             ComboRouteSet *out);

/* Strict repair keeps all rules and the ADC method. When a reference is
 * supplied, MIR locks refer to its physical wires, including disconnection. */
const char *combo_routes_repair(const ComboSpec *spec, const ComboRouteOptions *options,
                               ComboRouteSet *out);

/* Exact pending-setting edits, distinct from changes against the physical
 * reference. Strict repair leaves dormant MIR settings in the project. */
unsigned combo_routes_changes(const ComboSpec *spec, const ComboRouteSet *set, unsigned index,
                              ComboRouteChange changes[COMBO_ROUTE_CHANGE_LIMIT]);
const char *combo_routes_apply(ComboSpec *spec, const ComboRouteSet *set, unsigned index);

#endif
