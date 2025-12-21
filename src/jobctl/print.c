// Распечатать список всех job’ов
#include "jobctl.h"
#include "jobctl_internal.h"

//  печать job’ов
void jobctl_print_jobs(void) {
    jobctl_reap();
    ensure_current_valid();
    // проход по списку job’ов
    for (Job *j = g_jobs; j; j = j->next) {
        char mark = ' ';
        if (j->id == g_current_id) mark = '+';
        else if (j->id == g_prev_id) mark = '-';

        fprintf(stdout, "[%d]%c %-8s  %s%s\n", j->id, mark, state_str(j->state), j->cmdline ? j->cmdline : "(job)", j->background ? " &" : "");
    }
}
