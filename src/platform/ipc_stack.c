// The prebuilt ESP32-S3 core gives its "ipc0"/"ipc1" tasks 1 KB of stack. Arming the first GPIO interrupt after a
// boot allocates memory on that task, and a timer tick landing there overflowed it ("Stack canary ... (ipc1)", a
// restart while waking). The size is compiled into the core, so raise it where the task is created.
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>

BaseType_t __real_xTaskCreatePinnedToCore(TaskFunction_t code, const char* name, uint32_t stack, void* arg,
                                          UBaseType_t priority, TaskHandle_t* handle, BaseType_t core);

BaseType_t __wrap_xTaskCreatePinnedToCore(TaskFunction_t code, const char* name, uint32_t stack, void* arg,
                                          UBaseType_t priority, TaskHandle_t* handle, BaseType_t core) {
  if (stack < 2048 && name && strncmp(name, "ipc", 3) == 0) stack = 2048;
  return __real_xTaskCreatePinnedToCore(code, name, stack, arg, priority, handle, core);
}
