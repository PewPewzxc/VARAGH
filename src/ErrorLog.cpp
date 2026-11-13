#include "ErrorLog.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "activities/reader/ReadingStatsUtils.h"

namespace ErrorLog {

namespace {

constexpr char LOG_PATH[] = "/.crosspoint/error.log";
constexpr char OLD_LOG_PATH[] = "/.crosspoint/error.log.old";
constexpr size_t MAX_LOG_BYTES = 16U * 1024U;
// A card that cannot be written (removed, full, USB Drive) is retried this often, not every loop.
constexpr uint32_t RETRY_MS = 60000;

char session[112] = "";
bool sessionWritten = false;
bool lastFailed = false;
uint32_t lastTryMs = 0;

}  // namespace

void setSession(const char* note) {
  strncpy(session, note, sizeof(session) - 1);
  session[sizeof(session) - 1] = '\0';
}

bool pending() { return heldErrors().pending() && !(lastFailed && millis() - lastTryMs < RETRY_MS); }

void flush() {
  HeldErrors::Entry lines[4];
  size_t dropped = 0;
  const size_t count = heldErrors().take(lines, &dropped);
  if (count == 0 && dropped == 0) return;
  lastTryMs = millis();

  char when[24] = "";
  ReadingStatsDateTime now;
  if (getCurrentLocalReadingStatsDateTime(now)) {
    snprintf(when, sizeof(when), "%04u-%02u-%02u %02u:%02u ", now.date.year, now.date.month, now.date.day, now.hour,
             now.minute);
  }

  HalFile file = Storage.open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND);
  if (file && file.size() > MAX_LOG_BYTES) {
    file.close();
    Storage.remove(OLD_LOG_PATH);
    Storage.rename(LOG_PATH, OLD_LOG_PATH);
    file = Storage.open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND);
    sessionWritten = false;  // the new file starts with the session line too
  }
  if (!file) {
    // These lines are lost; a LOG_ERR here would only refill the hold with a line that cannot be written either.
    lastFailed = true;
    return;
  }
  lastFailed = false;

  char out[224];
  if (!sessionWritten) {
    const int n = snprintf(out, sizeof(out), "--- %s%s\n", when, session);
    if (n > 0) file.write(out, std::min(static_cast<size_t>(n), sizeof(out) - 1));
    sessionWritten = true;
  }
  for (size_t i = 0; i < count; i++) {
    const int n = snprintf(out, sizeof(out), "%s%s heap=%lu\n", when, lines[i].text,
                           static_cast<unsigned long>(lines[i].freeHeap));
    if (n > 0) file.write(out, std::min(static_cast<size_t>(n), sizeof(out) - 1));
  }
  if (dropped != 0) {
    const int n = snprintf(out, sizeof(out), "%s(%lu more error lines not kept)\n", when,
                           static_cast<unsigned long>(dropped));
    if (n > 0) file.write(out, std::min(static_cast<size_t>(n), sizeof(out) - 1));
  }
  file.close();
}

}  // namespace ErrorLog
