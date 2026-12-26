// One lib per core, same functions, so one program can drive both. See run.sh.
#include <stdint.h>
struct CoreLib { int (*open)(const uint8_t *, uint32_t, char *, int); void (*step)(uint8_t pad, int draw); void (*close)(); int (*jammed)(); const uint8_t *(*full)(); const uint8_t *(*ram)(); };
