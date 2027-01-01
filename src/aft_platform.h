#ifndef AFT_PLATFORM_H
#define AFT_PLATFORM_H

void aft_sleep_milliseconds(unsigned milliseconds);
int aft_run_process(const char *const *arguments, char *output,
                    unsigned output_size);
int aft_run_compiler(const char *source_path, int cpp, char *diagnostic,
                     unsigned diagnostic_size);
int aft_run_program(const char *executable_path, char *output,
                    unsigned output_size);

#endif
