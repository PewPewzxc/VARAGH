#pragma once

#include <cstdint>

#include "BookReadingStats.h"
#include "GlobalReadingStats.h"

// Shared by the EPUB and XTC readers, which keep their counters in memory until the book is closed.

// Adds one reading session. Under 10 seconds nothing counts, under a minute it is not a session of its own.
inline void commitReadingSession(BookReadingStats& book, GlobalReadingStats& global, const uint32_t seconds,
                                 const ReadingStatsDateTime* localStart) {
  if (seconds < 10) return;
  if (seconds >= 60) {
    book.sessionCount++;
    global.totalSessions++;
  }
  book.totalReadingSeconds += seconds;
  global.totalReadingSeconds += seconds;
  if (!localStart) return;
  book.recordReadingSpan(*localStart, seconds);
  global.recordReadingSpan(*localStart, seconds);
  if (seconds >= 120 && !book.startDateManual && !book.startDate.isValid()) book.startDate = localStart->date;
}

// After a statistics screen: takes over what was edited there and keeps the counters of the open session, which
// the card does not have yet. A smaller total on the card means that the statistics were reset there.
inline void importStatsEdits(BookReadingStats& book, const BookReadingStats& saved) {
  if (saved.totalReadingSeconds < book.totalReadingSeconds) {
    book = saved;
    return;
  }
  book.isCompleted = saved.isCompleted;
  book.startDateManual = saved.startDateManual;
  book.finishedDateManual = saved.finishedDateManual;
  book.startDate = saved.startDate;
  book.finishedDate = saved.finishedDate;
}

inline void importStatsEdits(GlobalReadingStats& global, const GlobalReadingStats& saved) {
  if (saved.totalReadingSeconds != global.totalReadingSeconds) {
    global = saved;
    return;
  }
  global.completedBooks = saved.completedBooks;
}
